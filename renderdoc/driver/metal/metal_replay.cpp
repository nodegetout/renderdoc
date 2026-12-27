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

#include "metal_replay.h"
#include "metal_apple_trace.h"
#include "maths/formatpacking.h"
#include "metal_buffer.h"
#include "metal_core.h"
#include "metal_device.h"
#include "metal_texture.h"
#include "serialise/rdcfile.h"

namespace
{
rdcstr MetalChunkName(uint32_t chunk)
{
  if(chunk < uint32_t(SystemChunk::FirstDriverChunk))
    return ToStr(SystemChunk(chunk));

  return ToStr(MetalChunk(chunk));
}

RDResult CreateMetalReplayDevice(RDCFile *rdc, const ReplayOptions &, IReplayDriver **driver)
{
  if(rdc && !RenderDoc::Inst().IsReplayApp())
    RETURN_ERROR_RESULT(ResultCode::APIInitFailed, "Metal replay requires a replay application marker");

  const int section = rdc ? rdc->SectionIndex(SectionType::FrameCapture) : -1;
  if(section >= 0 && rdc->GetSectionProperties(section).version == MetalAppleTraceVersion)
    *driver = CreateAppleTraceReplay();
  else
    *driver = new MetalReplay();
  return ResultCode::Succeeded;
}

DriverRegistration metalReplayRegistration(RDCDriver::Metal, &CreateMetalReplayDevice);
}

MetalReplay::~MetalReplay()
{
  WaitForReplaySubmissions();
  delete m_pDriver;
  delete m_StructuredFile;
}

void MetalReplay::Shutdown()
{
  delete this;
}

IReplayDriver *MetalReplay::MakeDummyDriver()
{
  SDFile *file = m_StructuredFile ? m_StructuredFile : new SDFile();
  m_StructuredFile = NULL;
  return new DummyDriver(this, {}, file, {});
}

APIProperties MetalReplay::GetAPIProperties()
{
  APIProperties props;
  props.pipelineType = GraphicsAPI::Metal;
  props.localRenderer = GraphicsAPI::Metal;
  return props;
}

DriverInformation MetalReplay::GetDriverInfo()
{
  return {};
}

RDResult MetalReplay::ReadLogInitialisation(RDCFile *rdc, bool storeStructuredBuffers)
{
  const int index = rdc->SectionIndex(SectionType::FrameCapture);
  if(index < 0)
    RETURN_ERROR_RESULT(ResultCode::FileCorrupted, "File does not contain a Metal capture section");

  const SectionProperties &section = rdc->GetSectionProperties(index);
  if(section.version != MetalInitParams::CurrentVersion)
    RETURN_ERROR_RESULT(ResultCode::APIIncompatibleVersion,
                        "Unsupported Metal capture version %llu", section.version);

  m_SectionVersion = section.version;
  m_TimeBase = rdc->GetTimestampBase();
  m_TimeFrequency = rdc->GetTimestampFrequency();
  m_FrameRecord.frameInfo.uncompressedFileSize = section.uncompressedSize;
  m_FrameRecord.frameInfo.compressedFileSize = section.compressedSize;
  m_FrameRecord.frameInfo.persistentSize = section.uncompressedSize;

  std::unique_ptr<StreamReader> sectionReader(rdc->ReadSection(index));
  if(sectionReader->IsErrored())
    return sectionReader->GetError();

  m_CaptureData.resize(sectionReader->GetSize());
  if(!sectionReader->Read(m_CaptureData.data(), m_CaptureData.size()))
    return sectionReader->GetError();

  // Obtain the captured device ID before registering its live counterpart with the resource
  // manager. Replay preserves capture IDs for all user-visible resources.
  StreamReader reader(m_CaptureData);
  ReadSerialiser ser(&reader, Ownership::Nothing);
  ser.SetVersion(m_SectionVersion);
  if(ser.ReadChunk<SystemChunk>() != SystemChunk::DriverInit || ser.IsErrored())
    RETURN_ERROR_RESULT(ResultCode::APIDataCorrupted, "Missing Metal driver initialisation");

  MetalInitParams params;
  ser.Serialise("m_InitParams"_lit, params);
  ser.EndChunk();
  if(ser.IsErrored() || params.DeviceID == ResourceId())
    RETURN_ERROR_RESULT(ResultCode::APIDataCorrupted, "Invalid captured Metal device");
  m_DeviceID = params.DeviceID;

  RDResult result = ReplayCapture(true, storeStructuredBuffers);
  if(result == ResultCode::Succeeded && !m_ComputeDispatches.empty())
  {
    m_ComputeBindingStore = ResourceIDGen::GetNewUniqueID();
    ResourceDescription &store = GetResourceDesc(m_ComputeBindingStore);
    store.type = ResourceType::DescriptorStore;
    store.SetCustomName("Compute Texture Bindings");
  }
  return result;
}

void MetalReplay::ReplayLog(uint32_t endEventID, ReplayLogType replayType)
{
  if(m_FatalError != ResultCode::Succeeded)
    return;

  m_EndEventID = endEventID;
  m_ReplayType = replayType;
  m_FatalError = ReplayCapture(false, false);
}

RDResult MetalReplay::ReplayCapture(bool loading, bool storeStructuredBuffers)
{
  std::unique_ptr<NS::AutoreleasePool, void (*)(NS::AutoreleasePool *)> pool(
      NS::AutoreleasePool::alloc()->init(), [](NS::AutoreleasePool *p) { p->release(); });

  // Re-read the captured initialisation to restore pre-frame resources for every replay range.
  // This also replaces transient command buffers, which Metal permits encoding only once.
  SAFE_DELETE(m_pDriver);
  MTL::Device *device = MTL::CreateSystemDefaultDevice();
  if(!device)
    RETURN_ERROR_RESULT(ResultCode::APIHardwareUnsupported, "No system Metal device is available");

  m_pDriver = new WrappedMTLDevice(device, m_DeviceID);
  m_pDriver->m_Replay = this;
  m_pDriver->m_State = loading ? CaptureState::LoadingReplaying : CaptureState::ActiveReplaying;
  m_pDriver->GetResourceManager()->SetState(m_pDriver->m_State);
  if(!m_pDriver->m_mtlCommandQueue)
    RETURN_ERROR_RESULT(ResultCode::APIInitFailed, "Could not create a Metal command queue");

  StreamReader reader(m_CaptureData);
  ReadSerialiser ser(&reader, Ownership::Nothing);
  ser.SetVersion(m_SectionVersion);
  ser.SetUserData(m_pDriver->GetResourceManager());
  if(loading)
  {
    ser.ConfigureStructuredExport(&MetalChunkName, storeStructuredBuffers, m_TimeBase,
                                  m_TimeFrequency);
    m_pDriver->m_StructuredFile = &ser.GetStructuredFile();
    m_pDriver->m_StructuredFile->version = m_SectionVersion;
  }

  m_EventID = 0;
  m_PendingEvents.clear();
  bool inFrame = false;
  bool reachedEnd = false;
  bool succeeded = true;
  MetalChunk failedChunk = MetalChunk::Max;
  while(!reader.AtEnd())
  {
    m_ChunkOffset = reader.GetOffset();
    const MetalChunk chunk = ser.ReadChunk<MetalChunk>();
    if(reader.IsErrored())
      break;

    if(SystemChunk(chunk) == SystemChunk::CaptureBegin)
    {
      inFrame = true;
      if(loading)
        m_FrameRecord.frameInfo.fileOffset = m_ChunkOffset;
    }
    else if(inFrame)
    {
      ++m_EventID;
      if(loading)
      {
        m_ChunkIndex = uint32_t(ser.GetStructuredFile().chunks.size() - 1);
        AddEvent();
      }
    }

    succeeded = m_pDriver->ProcessChunk(ser, chunk);
    ser.EndChunk();
    if(!succeeded || reader.IsErrored())
    {
      failedChunk = chunk;
      break;
    }
    if(loading)
      RenderDoc::Inst().SetProgress(LoadProgress::FileInitialRead,
                                    float(reader.GetOffset()) / float(reader.GetSize()));

    if(SystemChunk(chunk) == SystemChunk::CaptureEnd)
    {
      reachedEnd = inFrame;
      break;
    }
  }

  const bool gpuSucceeded = WaitForReplaySubmissions();
  m_pDriver->m_StructuredFile = NULL;
  if(reader.IsErrored())
    return reader.GetError();
  if(!succeeded)
    RETURN_ERROR_RESULT(ResultCode::APIReplayFailed, "Failed to replay Metal chunk %s",
                        MetalChunkName(uint32_t(failedChunk)).c_str());
  if(!reachedEnd)
    RETURN_ERROR_RESULT(ResultCode::APIDataCorrupted, "Metal capture has no frame end");
  if(!gpuSucceeded)
    RETURN_ERROR_RESULT(ResultCode::APIReplayFailed, "Metal GPU command buffer execution failed");

  if(loading)
  {
    m_StructuredFile = new SDFile;
    m_StructuredFile->Swap(ser.GetStructuredFile());
    m_pDriver->m_State = CaptureState::ActiveReplaying;
    m_pDriver->GetResourceManager()->SetState(m_pDriver->m_State);
  }
  return ResultCode::Succeeded;
}

bool MetalReplay::WaitForReplaySubmissions()
{
  bool success = true;
  for(MTL::CommandBuffer *buffer : m_Submitted)
  {
    buffer->waitUntilCompleted();
    if(buffer->status() == MTL::CommandBufferStatusError)
    {
      RDCERR("Metal replay command buffer failed: %s",
             buffer->error() ? buffer->error()->localizedDescription()->utf8String() : "unknown error");
      success = false;
    }
  }
  m_Submitted.clear();
  return success;
}

void MetalReplay::AddEvent()
{
  APIEvent event;
  event.eventId = m_EventID;
  event.chunkIndex = m_ChunkIndex;
  event.fileOffset = m_ChunkOffset;
  m_PendingEvents.push_back(event);
}

void MetalReplay::AddAction(const ActionDescription &action)
{
  ActionDescription recorded = action;
  recorded.eventId = m_EventID;
  recorded.actionId = uint32_t(m_FrameRecord.actionList.size() + 1);
  recorded.events.swap(m_PendingEvents);
  for(ResourceId output : recorded.outputs)
  {
    if(output != ResourceId())
      m_Usage[output].push_back(EventUsage(m_EventID, ResourceUsage::ColorTarget));
  }
  if(recorded.depthOut != ResourceId())
    m_Usage[recorded.depthOut].push_back(EventUsage(m_EventID, ResourceUsage::DepthStencilTarget));
  m_FrameRecord.actionList.push_back(std::move(recorded));
}

ResourceDescription &MetalReplay::GetResourceDesc(ResourceId id)
{
  auto it = m_ResourceIdx.find(id);
  if(it == m_ResourceIdx.end())
  {
    m_ResourceIdx[id] = m_Resources.size();
    m_Resources.push_back(ResourceDescription());
    m_Resources.back().resourceId = id;
    return m_Resources.back();
  }
  return m_Resources[it->second];
}

rdcarray<EventUsage> MetalReplay::GetUsage(ResourceId id)
{
  auto usage = m_Usage.find(id);
  return usage == m_Usage.end() ? rdcarray<EventUsage>() : usage->second;
}

bool MetalReplay::IsRenderOutput(ResourceId id)
{
  return m_Usage.find(id) != m_Usage.end() || (id != ResourceId() && m_pDriver &&
                                              m_pDriver->m_LastPresentedImage == id);
}

MTL::Texture *MetalReplay::GetDisplayTexture(ResourceId id)
{
  auto resource = m_ResourceIdx.find(id);
  if(!m_pDriver || resource == m_ResourceIdx.end())
    return NULL;
  const ResourceType type = m_Resources[resource->second].type;
  if(type != ResourceType::Texture && type != ResourceType::SwapchainImage)
    return NULL;
  return Unwrap<MTL::Texture *>(m_pDriver->GetResourceManager()->GetResource(id, true));
}

TextureDescription MetalReplay::GetTexture(ResourceId id)
{
  TextureDescription desc = {};
  MTL::Texture *texture = GetDisplayTexture(id);
  if(!texture)
    return desc;

  desc.resourceId = id;
  desc.format = MakeResourceFormat(texture->pixelFormat());
  desc.width = uint32_t(texture->width());
  desc.height = uint32_t(texture->height());
  desc.depth = uint32_t(texture->depth());
  desc.mips = uint32_t(texture->mipmapLevelCount());
  desc.arraysize = uint32_t(texture->arrayLength());
  desc.msSamp = uint32_t(texture->sampleCount());
  desc.dimension = 2;
  switch(texture->textureType())
  {
    case MTL::TextureType1D: desc.type = TextureType::Texture1D; desc.dimension = 1; break;
    case MTL::TextureType1DArray: desc.type = TextureType::Texture1DArray; desc.dimension = 1; break;
    case MTL::TextureType2D: desc.type = TextureType::Texture2D; break;
    case MTL::TextureType2DArray: desc.type = TextureType::Texture2DArray; break;
    case MTL::TextureType2DMultisample: desc.type = TextureType::Texture2DMS; break;
    case MTL::TextureType2DMultisampleArray: desc.type = TextureType::Texture2DMSArray; break;
    case MTL::TextureType3D: desc.type = TextureType::Texture3D; desc.dimension = 3; break;
    case MTL::TextureTypeCube: desc.type = TextureType::TextureCube; desc.cubemap = true; break;
    case MTL::TextureTypeCubeArray: desc.type = TextureType::TextureCubeArray; desc.cubemap = true; break;
    case MTL::TextureTypeTextureBuffer: desc.type = TextureType::Buffer; desc.dimension = 1; break;
    default: desc.type = TextureType::Unknown; break;
  }
  if(desc.cubemap)
    desc.arraysize *= 6;

  if(texture->usage() & MTL::TextureUsageShaderRead)
    desc.creationFlags |= TextureCategory::ShaderRead;
  if(texture->usage() & MTL::TextureUsageShaderWrite)
    desc.creationFlags |= TextureCategory::ShaderReadWrite;
  if(texture->usage() & MTL::TextureUsageRenderTarget)
  {
    const bool depthStencil = desc.format.compType == CompType::Depth ||
                              desc.format.type == ResourceFormatType::S8;
    desc.creationFlags |= depthStencil ? TextureCategory::DepthTarget : TextureCategory::ColorTarget;
  }
  if(m_Resources[m_ResourceIdx.at(id)].type == ResourceType::SwapchainImage)
    desc.creationFlags |= TextureCategory::SwapBuffer;

  for(uint32_t mip = 0; mip < desc.mips; ++mip)
    desc.byteSize += GetByteSize(desc.width, desc.height, desc.depth, texture->pixelFormat(), mip);
  desc.byteSize *= desc.arraysize * desc.msSamp;
  return desc;
}

rdcarray<TextureDescription> MetalReplay::GetTextures()
{
  rdcarray<TextureDescription> textures;
  for(const ResourceDescription &resource : m_Resources)
  {
    if(resource.type == ResourceType::Texture || resource.type == ResourceType::SwapchainImage)
      textures.push_back(GetTexture(resource.resourceId));
  }
  return textures;
}

BufferDescription MetalReplay::GetBuffer(ResourceId id)
{
  BufferDescription desc = {};
  auto resource = m_ResourceIdx.find(id);
  if(!m_pDriver || resource == m_ResourceIdx.end() ||
     m_Resources[resource->second].type != ResourceType::Buffer)
    return desc;
  MTL::Buffer *buffer =
      Unwrap<MTL::Buffer *>(m_pDriver->GetResourceManager()->GetResource(id, true));
  if(buffer)
  {
    desc.resourceId = id;
    desc.length = buffer->length();
  }
  return desc;
}

rdcarray<BufferDescription> MetalReplay::GetBuffers()
{
  rdcarray<BufferDescription> buffers;
  for(const ResourceDescription &resource : m_Resources)
  {
    if(resource.type == ResourceType::Buffer)
      buffers.push_back(GetBuffer(resource.resourceId));
  }
  return buffers;
}

void MetalReplay::GetTextureData(ResourceId id, const Subresource &sub,
                                 const GetTextureDataParams &params, bytebuf &data)
{
  data.clear();
  MTL::Texture *texture = GetDisplayTexture(id);
  if(!texture || texture->sampleCount() != 1 || sub.mip >= texture->mipmapLevelCount())
    return;

  const TextureDescription desc = GetTexture(id);
  if(sub.slice >= desc.arraysize || desc.format.type != ResourceFormatType::Regular ||
     (params.remap != RemapTexture::NoRemap && params.remap != RemapTexture::RGBA8))
    return;

  const uint32_t width = RDCMAX(1U, desc.width >> sub.mip);
  const uint32_t height = RDCMAX(1U, desc.height >> sub.mip);
  const uint32_t depth = RDCMAX(1U, desc.depth >> sub.mip);
  const size_t pixelSize = desc.format.compCount * desc.format.compByteWidth;
  const size_t rowSize = width * pixelSize;
  const size_t rowPitch = AlignUp(rowSize, size_t(256));
  const size_t imagePitch = rowPitch * height;

  std::unique_ptr<NS::AutoreleasePool, void (*)(NS::AutoreleasePool *)> pool(
      NS::AutoreleasePool::alloc()->init(), [](NS::AutoreleasePool *p) { p->release(); });
  MTL::Device *device = Unwrap(m_pDriver);
  std::unique_ptr<MTL::Buffer, void (*)(MTL::Buffer *)> staging(
      device->newBuffer(imagePitch * depth, MTL::ResourceStorageModeShared),
      [](MTL::Buffer *buffer) { buffer->release(); });
  if(!staging)
    return;

  MTL::CommandBuffer *cmd = m_pDriver->m_mtlCommandQueue->commandBuffer();
  MTL::BlitCommandEncoder *blit = cmd->blitCommandEncoder();
  blit->copyFromTexture(texture, sub.slice, sub.mip, MTL::Origin(0, 0, 0),
                        MTL::Size(width, height, depth), staging.get(), 0, rowPitch, imagePitch);
  blit->endEncoding();
  cmd->commit();
  cmd->waitUntilCompleted();
  if(cmd->status() != MTL::CommandBufferStatusCompleted)
  {
    RDCERR("Metal texture readback failed");
    return;
  }

  const byte *pixels = (const byte *)staging->contents();
  const size_t rowCount = size_t(height) * depth;
  if(params.remap == RemapTexture::NoRemap)
  {
    data.resize(rowSize * rowCount);
    for(size_t row = 0; row < rowCount; ++row)
      memcpy(data.data() + row * rowSize, pixels + row * rowPitch, rowSize);
    return;
  }

  data.resize(size_t(width) * rowCount * 4);
  const float range = params.whitePoint - params.blackPoint;
  const float scale = range > 0.0f ? 1.0f / range : 1.0f;
  ResourceFormat format = desc.format;
  if(params.typeCast != CompType::Typeless)
    format.compType = params.typeCast;

  byte *dest = data.data();
  for(size_t row = 0; row < rowCount; ++row)
  {
    for(uint32_t x = 0; x < width; ++x)
    {
      const FloatVector color =
          DecodeFormattedComponents(format, pixels + row * rowPitch + x * pixelSize);
      const float channels[] = {color.x, color.y, color.z, color.w};
      for(float channel : channels)
        *dest++ = byte(255.0f * RDCCLAMP((channel - params.blackPoint) * scale, 0.0f, 1.0f) + 0.5f);
    }
  }
}

void MetalReplay::PickPixel(ResourceId id, uint32_t x, uint32_t y, const Subresource &sub,
                            CompType typeCast, float pixel[4])
{
  RDCEraseMem(pixel, 4 * sizeof(float));
  const TextureDescription desc = GetTexture(id);
  if(desc.resourceId == ResourceId() || sub.mip >= desc.mips)
    return;
  const uint32_t width = RDCMAX(1U, desc.width >> sub.mip);
  const uint32_t height = RDCMAX(1U, desc.height >> sub.mip);
  if(x >= width || y >= height)
    return;

  bytebuf data;
  GetTextureData(id, sub, GetTextureDataParams(), data);
  if(data.empty())
    return;

  ResourceFormat format = desc.format;
  if(typeCast != CompType::Typeless)
    format.compType = typeCast;
  const size_t offset = (size_t(y) * width + x) * format.compByteWidth * format.compCount;
  PixelValue decoded = {};
  DecodePixelData(format, data.data() + offset, decoded);
  memcpy(pixel, decoded.floatValue.data(), 4 * sizeof(float));
}

void MetalReplay::GetBufferData(ResourceId id, uint64_t offset, uint64_t length, bytebuf &data)
{
  data.clear();
  const BufferDescription desc = GetBuffer(id);
  if(desc.resourceId == ResourceId() || offset >= desc.length)
    return;
  length = length ? RDCMIN(length, desc.length - offset) : desc.length - offset;

  MTL::Buffer *buffer = Unwrap<MTL::Buffer *>(m_pDriver->GetResourceManager()->GetResource(id));
  if(buffer->storageMode() == MTL::StorageModeShared)
  {
    data.assign((const byte *)buffer->contents() + offset, length);
    return;
  }

  std::unique_ptr<NS::AutoreleasePool, void (*)(NS::AutoreleasePool *)> pool(
      NS::AutoreleasePool::alloc()->init(), [](NS::AutoreleasePool *p) { p->release(); });
  std::unique_ptr<MTL::Buffer, void (*)(MTL::Buffer *)> staging(
      Unwrap(m_pDriver)->newBuffer(length, MTL::ResourceStorageModeShared),
      [](MTL::Buffer *b) { b->release(); });
  if(!staging)
    return;

  MTL::CommandBuffer *cmd = m_pDriver->m_mtlCommandQueue->commandBuffer();
  MTL::BlitCommandEncoder *blit = cmd->blitCommandEncoder();
  blit->copyFromBuffer(buffer, offset, staging.get(), 0, length);
  blit->endEncoding();
  cmd->commit();
  cmd->waitUntilCompleted();
  if(cmd->status() == MTL::CommandBufferStatusCompleted)
    data.assign((const byte *)staging->contents(), length);
}
