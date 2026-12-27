/******************************************************************************
 * The MIT License (MIT)
 *
 * Copyright (c) 2022-2026 Baldur Karlsson
 *
 * Permission is hereby granted, free of charge, to any person obtaining a copy
 * of this software and associated documentation files (the "Software"), to deal
 * in the Software without restriction, including without limitation the rights
 * to use, copy, modify, merge, publish, distribute, sublicense, and/or sell
 * copies of the Software, and to permit persons to whom the Software is
 * furnished to do so, subject to the following conditions:
 *
 * The above copyright notice and this permission notice shall be included in
 * all copies or substantial portions of the Software.
 *
 * THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR
 * IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF MERCHANTABILITY,
 * FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. IN NO EVENT SHALL THE
 * AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER
 * LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING FROM,
 * OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER DEALINGS IN
 * THE SOFTWARE.
 ******************************************************************************/

#include "metal_buffer.h"
#include "metal_common.h"
#include "metal_device.h"
#include "metal_texture.h"

static rdcliteral NameOfType(MetalResourceType type)
{
  switch(type)
  {
    case eResBuffer: return "MTLBuffer"_lit;
    case eResTexture: return "MTLTexture"_lit;
    default: break;
  }
  return "MTLResource"_lit;
}

namespace
{
struct TextureInitialSubresource
{
  MTL::Size size;
  size_t slice;
  size_t mip;
  size_t offset;
  size_t rowPitch;
  size_t imagePitch;
};

size_t GetTextureInitialLayout(MTL::Texture *texture,
                               rdcarray<TextureInitialSubresource> &subresources)
{
  const ResourceFormat format = MakeResourceFormat(texture->pixelFormat());
  if(texture->sampleCount() != 1 || texture->framebufferOnly() ||
     texture->storageMode() == MTL::StorageModeMemoryless ||
     format.type != ResourceFormatType::Regular || format.compType == CompType::Depth ||
     format.compByteWidth == 0 || format.compCount == 0)
    return 0;

  size_t sliceCount;
  switch(texture->textureType())
  {
    case MTL::TextureType1D:
    case MTL::TextureType2D:
    case MTL::TextureType3D: sliceCount = 1; break;
    case MTL::TextureType1DArray:
    case MTL::TextureType2DArray: sliceCount = texture->arrayLength(); break;
    case MTL::TextureTypeCube:
    case MTL::TextureTypeCubeArray: sliceCount = texture->arrayLength() * 6; break;
    default: return 0;
  }

  size_t offset = 0;
  for(size_t slice = 0; slice < sliceCount; ++slice)
  {
    for(size_t mip = 0; mip < texture->mipmapLevelCount(); ++mip)
    {
      const MTL::Size size(RDCMAX<NS::UInteger>(1, texture->width() >> mip),
                           RDCMAX<NS::UInteger>(1, texture->height() >> mip),
                           RDCMAX<NS::UInteger>(1, texture->depth() >> mip));
      const size_t pixelSize = format.compByteWidth * format.compCount;
      const size_t rowPitch = AlignUp<size_t>(size.width * pixelSize, 256);
      const size_t imagePitch = rowPitch * size.height;
      subresources.push_back({size, slice, mip, offset, rowPitch, imagePitch});
      offset += imagePitch * size.depth;
    }
  }
  return offset;
}

bool TransferTextureInitialContents(MTL::Device *device, MTL::CommandQueue *queue,
                                    MTL::Texture *texture, bytebuf &contents, bool upload)
{
  rdcarray<TextureInitialSubresource> subresources;
  const size_t length = GetTextureInitialLayout(texture, subresources);
  if(length == 0 || (upload && length != contents.size()))
    return false;

  std::unique_ptr<NS::AutoreleasePool, void (*)(NS::AutoreleasePool *)> pool(
      NS::AutoreleasePool::alloc()->init(), [](NS::AutoreleasePool *p) { p->release(); });
  std::unique_ptr<MTL::Buffer, void (*)(MTL::Buffer *)> staging(
      upload ? device->newBuffer(contents.data(), length, MTL::ResourceStorageModeShared)
             : device->newBuffer(length, MTL::ResourceStorageModeShared),
      [](MTL::Buffer *buffer) { buffer->release(); });
  if(!staging)
    return false;

  // The blits leave row padding untouched, so initialize it before storing the readback bytes.
  if(!upload)
    memset(staging->contents(), 0, length);

  MTL::CommandBuffer *commandBuffer = queue->commandBuffer();
  MTL::BlitCommandEncoder *blit = commandBuffer->blitCommandEncoder();
  for(const TextureInitialSubresource &sub : subresources)
  {
    if(upload)
      blit->copyFromBuffer(staging.get(), sub.offset, sub.rowPitch, sub.imagePitch, sub.size,
                           texture, sub.slice, sub.mip, MTL::Origin(0, 0, 0));
    else
      blit->copyFromTexture(texture, sub.slice, sub.mip, MTL::Origin(0, 0, 0), sub.size,
                            staging.get(), sub.offset, sub.rowPitch, sub.imagePitch);
  }
  blit->endEncoding();
  commandBuffer->commit();
  commandBuffer->waitUntilCompleted();
  if(commandBuffer->status() != MTL::CommandBufferStatusCompleted)
    return false;

  if(!upload)
    contents.assign((const byte *)staging->contents(), length);
  return true;
}
}    // namespace

bool WrappedMTLDevice::Prepare_InitialState(WrappedMTLObject *res)
{
  ResourceId id = GetResourceManager()->GetID(res);

  MetalResourceType type = res->m_Record->m_Type;

  if(type == eResBuffer)
  {
    WrappedMTLBuffer *buffer = (WrappedMTLBuffer *)res;
    MTL::Buffer *mtlBuffer = Unwrap(buffer);
    MTL::Buffer *mtlSharedBuffer = NULL;
    MTL::StorageMode storageMode = mtlBuffer->storageMode();
    size_t len = mtlBuffer->length();
    byte *data = NULL;
    if(storageMode == MTL::StorageModeShared)
    {
      // MTLStorageModeShared buffers are automatically synchronized
      data = (byte *)mtlBuffer->contents();
    }
    else if(storageMode == MTL::StorageModeManaged)
    {
      // MTLStorageModeManaged buffers need to call MTLBlitCommandEncoder::synchronizeResource
      MTL::CommandBuffer *mtlCommandBuffer = m_mtlCommandQueue->commandBuffer();
      MTL::BlitCommandEncoder *mtlBlitEncoder = mtlCommandBuffer->blitCommandEncoder();
      mtlBlitEncoder->synchronizeResource(mtlBuffer);
      mtlBlitEncoder->endEncoding();
      mtlCommandBuffer->commit();
      mtlCommandBuffer->waitUntilCompleted();
      data = (byte *)mtlBuffer->contents();
    }
    else if(storageMode == MTL::StorageModePrivate)
    {
      // TODO: postpone readback until data is required
      // TODO: batch readback for multiple resources to avoid sync per resource
      // MTLStorageModePrivate buffer need to copy into a temporary MTLStorageModeShared buffer
      mtlSharedBuffer = Unwrap(this)->newBuffer(len, MTL::ResourceStorageModeShared);
      MTL::CommandBuffer *mtlCommandBuffer = m_mtlCommandQueue->commandBuffer();
      MTL::BlitCommandEncoder *mtlBlitEncoder = mtlCommandBuffer->blitCommandEncoder();
      mtlBlitEncoder->copyFromBuffer(mtlBuffer, 0, mtlSharedBuffer, 0, len);
      mtlBlitEncoder->endEncoding();
      mtlCommandBuffer->commit();
      mtlCommandBuffer->waitUntilCompleted();
      data = (byte *)mtlSharedBuffer->contents();
    }
    else
    {
      RDCERR("Unhandled buffer storage mode 0x%X", storageMode);
    }

    bytebuf bufferContents(data, len);
    MetalInitialContents initialContents(type, bufferContents);
    GetResourceManager()->SetInitialContents(id, initialContents);
    if(mtlSharedBuffer)
    {
      mtlSharedBuffer->release();
    }
    if(storageMode == MTL::StorageModeShared)
    {
      // Set the base snapshot to match the initial contents
      MetalBufferInfo *bufInfo = res->m_Record->bufInfo;
      if(bufInfo->baseSnapshot.isEmpty())
        bufInfo->baseSnapshot.resize(len);
      RDCASSERTEQUAL(bufInfo->baseSnapshot.size(), len);
      memcpy(bufInfo->baseSnapshot.data(), bufferContents.data(), len);
    }
    return true;
  }
  else if(type == eResTexture)
  {
    MTL::Texture *texture = Unwrap((WrappedMTLTexture *)res);
    bytebuf contents;
    if(!TransferTextureInitialContents(Unwrap(this), m_mtlCommandQueue, texture, contents, false))
    {
      RDCWARN("Could not snapshot Metal texture %s format %u", ToStr(id).c_str(),
              (uint32_t)texture->pixelFormat());
      return false;
    }
    GetResourceManager()->SetInitialContents(id, MetalInitialContents(type, contents));
    return true;
  }
  else
  {
    RDCERR("Unhandled resource type %d", type);
  }

  return false;
}

uint64_t WrappedMTLDevice::GetSize_InitialState(ResourceId id, const MetalInitialContents &initial)
{
  uint64_t ret = 128;

  if(initial.type == eResBuffer || initial.type == eResTexture)
  {
    ret += uint64_t(initial.resourceContents.size() + WriteSerialiser::GetChunkAlignment());
    return ret;
  }

  RDCERR("Unhandled resource type %s", ToStr(initial.type).c_str());
  return 0;
}

template <typename SerialiserType>
bool WrappedMTLDevice::Serialise_InitialState(SerialiserType &ser, ResourceId id,
                                              MetalResourceRecord *record,
                                              const MetalInitialContents *initial)
{
  SERIALISE_ELEMENT_LOCAL(type, initial->type);
  SERIALISE_ELEMENT(id).TypedAs(NameOfType(type)).Important();
  if(type == eResBuffer)
  {
    SERIALISE_CHECK_READ_ERRORS();

    bytebuf contents;
    if(ser.IsWriting())
    {
      ser.Serialise("Contents"_lit, initial->resourceContents);
    }
    else
    {
      ser.Serialise("Contents"_lit, contents);
    }

    SERIALISE_CHECK_READ_ERRORS();
    if(IsReplayingAndReading())
    {
      MTL::Buffer *buffer = Unwrap<MTL::Buffer *>(GetResourceManager()->GetResource(id, true));
      if(!buffer || buffer->length() != contents.size())
        return false;

      if(buffer->storageMode() != MTL::StorageModePrivate)
      {
        if(!buffer->contents())
          return false;
        memcpy(buffer->contents(), contents.data(), contents.size());
        if(buffer->storageMode() == MTL::StorageModeManaged)
          buffer->didModifyRange(NS::Range::Make(0, contents.size()));
      }
      else
      {
        MTL::Buffer *staging =
            Unwrap(this)->newBuffer(contents.data(), contents.size(), MTL::ResourceStorageModeShared);
        if(!staging)
          return false;
        MTL::CommandBuffer *commandBuffer = m_mtlCommandQueue->commandBuffer();
        MTL::BlitCommandEncoder *blit = commandBuffer->blitCommandEncoder();
        blit->copyFromBuffer(staging, 0, buffer, 0, contents.size());
        blit->endEncoding();
        commandBuffer->commit();
        commandBuffer->waitUntilCompleted();
        staging->release();
        if(commandBuffer->status() != MTL::CommandBufferStatusCompleted)
          return false;
      }
    }
    return true;
  }
  if(type == eResTexture)
  {
    bytebuf contents;
    if(ser.IsWriting())
      ser.Serialise("Contents"_lit, initial->resourceContents);
    else
      ser.Serialise("Contents"_lit, contents);

    SERIALISE_CHECK_READ_ERRORS();
    if(IsReplayingAndReading())
    {
      MTL::Texture *texture = Unwrap<MTL::Texture *>(GetResourceManager()->GetResource(id, true));
      if(!texture ||
         !TransferTextureInitialContents(Unwrap(this), m_mtlCommandQueue, texture, contents, true))
        return false;

      GetResourceManager()->SetInitialContents(id, MetalInitialContents(type, contents));
    }
    return true;
  }
  RDCERR("Unhandled resource type %d", type);
  return false;
}

void WrappedMTLDevice::Create_InitialState(ResourceId id, WrappedMTLObject *live, bool hasData)
{
  // Replay recreates each resource from its creation chunk before reading saved initial contents.
}

void WrappedMTLDevice::Apply_InitialState(WrappedMTLObject *live, MetalInitialContents &initial)
{
  if(initial.type == eResTexture)
  {
    MTL::Texture *texture = Unwrap((WrappedMTLTexture *)live);
    if(!TransferTextureInitialContents(Unwrap(this), m_mtlCommandQueue, texture,
                                       initial.resourceContents, true))
      RDCERR("Could not restore Metal texture %s", ToStr(GetResID(live)).c_str());
  }
}

INSTANTIATE_FUNCTION_SERIALISED(WrappedMTLDevice, void, InitialState, ResourceId id,
                                MetalResourceRecord *record, const MetalInitialContents *initial);
