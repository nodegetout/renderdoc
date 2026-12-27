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

#include "metal_command_buffer.h"
#include "metal_blit_command_encoder.h"
#include "metal_device.h"
#include "metal_replay.h"
#include "metal_render_command_encoder.h"
#include "metal_resources.h"
#include "metal_texture.h"

WrappedMTLCommandBuffer::WrappedMTLCommandBuffer(MTL::CommandBuffer *realMTLCommandBuffer,
                                                 ResourceId objId, WrappedMTLDevice *wrappedMTLDevice)
    : WrappedMTLObject(realMTLCommandBuffer, objId, wrappedMTLDevice, wrappedMTLDevice->GetStateRef())
{
  if(realMTLCommandBuffer && objId != ResourceId())
    AllocateObjCBridge(this);
}

template <typename SerialiserType>
bool WrappedMTLCommandBuffer::Serialise_blitCommandEncoder(SerialiserType &ser,
                                                           WrappedMTLBlitCommandEncoder *encoder)
{
  SERIALISE_ELEMENT_LOCAL(CommandBuffer, this);
  SERIALISE_ELEMENT_LOCAL(BlitCommandEncoder, GetResID(encoder))
      .TypedAs("MTLBlitCommandEncoder"_lit);

  SERIALISE_CHECK_READ_ERRORS();

  if(IsReplayingAndReading() && m_Device->AllowReplayCommands())
  {
    if(!CommandBuffer)
      return false;
    MTL::BlitCommandEncoder *realEncoder = Unwrap(CommandBuffer)->blitCommandEncoder();
    if(!realEncoder)
      return false;
    realEncoder->retain();
    WrappedMTLBlitCommandEncoder *wrappedEncoder;
    GetResourceManager()->WrapResource(BlitCommandEncoder, realEncoder, wrappedEncoder);
    wrappedEncoder->SetCommandBuffer(CommandBuffer);
  }
  return true;
}

WrappedMTLBlitCommandEncoder *WrappedMTLCommandBuffer::blitCommandEncoder()
{
  MTL::BlitCommandEncoder *realMTLBlitCommandEncoder;
  SERIALISE_TIME_CALL(realMTLBlitCommandEncoder = Unwrap(this)->blitCommandEncoder());
  if(!realMTLBlitCommandEncoder)
    return NULL;

  WrappedMTLBlitCommandEncoder *wrappedMTLBlitCommandEncoder;
  ResourceId id = GetResourceManager()->WrapResource(ResourceId(), realMTLBlitCommandEncoder,
                                                     wrappedMTLBlitCommandEncoder);
  wrappedMTLBlitCommandEncoder->SetCommandBuffer(this);
  if(IsCaptureMode(m_State))
  {
    Chunk *chunk = NULL;
    {
      CACHE_THREAD_SERIALISER();
      SCOPED_SERIALISE_CHUNK(MetalChunk::MTLCommandBuffer_blitCommandEncoder);
      Serialise_blitCommandEncoder(ser, wrappedMTLBlitCommandEncoder);
      chunk = scope.Get();
    }
    MetalResourceRecord *bufferRecord = GetRecord(this);
    bufferRecord->AddChunk(chunk);

    MetalResourceRecord *encoderRecord =
        GetResourceManager()->AddResourceRecord(wrappedMTLBlitCommandEncoder);
  }
  else
  {
    // TODO: implement RD MTL replay
    //     GetResourceManager()->AddLiveResource(id, *wrappedMTLLibrary);
  }
  return wrappedMTLBlitCommandEncoder;
}

static void PreservePartialReplayAttachment(RDMTL::RenderPassAttachmentDescriptor &attachment)
{
  if(!attachment.texture)
    return;

  const bool memoryless = Unwrap(attachment.texture)->storageMode() == MTL::StorageModeMemoryless;
  if(attachment.resolveTexture)
  {
    attachment.storeAction = memoryless ? MTL::StoreActionMultisampleResolve
                                        : MTL::StoreActionStoreAndMultisampleResolve;
  }
  else
  {
    attachment.storeAction = memoryless ? MTL::StoreActionDontCare : MTL::StoreActionStore;
  }
}

template <typename SerialiserType>
bool WrappedMTLCommandBuffer::Serialise_renderCommandEncoderWithDescriptor(
    SerialiserType &ser, WrappedMTLRenderCommandEncoder *encoder,
    RDMTL::RenderPassDescriptor &descriptor)
{
  SERIALISE_ELEMENT_LOCAL(CommandBuffer, this);
  SERIALISE_ELEMENT_LOCAL(RenderCommandEncoder, GetResID(encoder))
      .TypedAs("MTLRenderCommandEncoder"_lit);
  SERIALISE_ELEMENT(descriptor).Important();

  SERIALISE_CHECK_READ_ERRORS();

  if(IsReplayingAndReading())
  {
    if(!m_Device->AllowReplayCommands())
      return true;
    if(!CommandBuffer)
      return false;

    const bool partialPass = m_Device->IsPartialReplayRenderPass(RenderCommandEncoder);
    if(partialPass)
    {
      // The capture can choose the store action after the selected event. A shortened pass
      // still needs to preserve its outputs so the texture viewer can inspect that event.
      for(auto &attachment : descriptor.colorAttachments)
        PreservePartialReplayAttachment(attachment);
      PreservePartialReplayAttachment(descriptor.depthAttachment);
      PreservePartialReplayAttachment(descriptor.stencilAttachment);
    }

    MTL::RenderPassDescriptor *mtlDescriptor(descriptor);
    MTL::RenderCommandEncoder *realEncoder = Unwrap(CommandBuffer)->renderCommandEncoder(mtlDescriptor);
    mtlDescriptor->release();
    if(!realEncoder)
      return false;

    realEncoder->retain();
    WrappedMTLRenderCommandEncoder *wrappedEncoder;
    GetResourceManager()->WrapResource(RenderCommandEncoder, realEncoder, wrappedEncoder);
    wrappedEncoder->SetCommandBuffer(CommandBuffer);
    wrappedEncoder->m_ReplayPartialPass = partialPass;

    ActionDescription action;
    action.customName = "Begin Render Pass";
    action.flags = ActionFlags::PassBoundary | ActionFlags::BeginPass;
    for(size_t i = 0; i < RDCMIN(descriptor.colorAttachments.size(), action.outputs.size()); i++)
    {
      const auto &attachment = descriptor.colorAttachments[i];
      action.outputs[i] = GetResID(attachment.texture);

      if(attachment.texture && attachment.loadAction == MTL::LoadActionClear)
        action.flags |= ActionFlags::Clear | ActionFlags::ClearColor;
    }
    action.depthOut = GetResID(descriptor.depthAttachment.texture);
    if(descriptor.depthAttachment.texture &&
       descriptor.depthAttachment.loadAction == MTL::LoadActionClear)
      action.flags |= ActionFlags::Clear | ActionFlags::ClearDepthStencil;
    wrappedEncoder->m_ReplayOutputs = action.outputs;
    wrappedEncoder->m_ReplayDepthOutput = action.depthOut;
    AddAction(action);
  }
  return true;
}

WrappedMTLRenderCommandEncoder *WrappedMTLCommandBuffer::renderCommandEncoderWithDescriptor(
    RDMTL::RenderPassDescriptor &descriptor)
{
  MTL::RenderCommandEncoder *realMTLRenderCommandEncoder;
  MTL::RenderPassDescriptor *mtlDescriptor(descriptor);
  SERIALISE_TIME_CALL(realMTLRenderCommandEncoder =
                          Unwrap(this)->renderCommandEncoder(mtlDescriptor));
  mtlDescriptor->release();
  WrappedMTLRenderCommandEncoder *wrappedMTLRenderCommandEncoder;
  ResourceId id = GetResourceManager()->WrapResource(ResourceId(), realMTLRenderCommandEncoder,
                                                     wrappedMTLRenderCommandEncoder);
  wrappedMTLRenderCommandEncoder->SetCommandBuffer(this);
  if(IsCaptureMode(m_State))
  {
    Chunk *chunk = NULL;
    {
      CACHE_THREAD_SERIALISER();
      SCOPED_SERIALISE_CHUNK(MetalChunk::MTLCommandBuffer_renderCommandEncoderWithDescriptor);
      Serialise_renderCommandEncoderWithDescriptor(ser, wrappedMTLRenderCommandEncoder, descriptor);
      chunk = scope.Get();
    }
    MetalResourceRecord *bufferRecord = GetRecord(this);
    bufferRecord->AddChunk(chunk);

    MetalResourceRecord *encoderRecord =
        GetResourceManager()->AddResourceRecord(wrappedMTLRenderCommandEncoder);

    auto markAttachment = [bufferRecord](const RDMTL::RenderPassAttachmentDescriptor &attachment) {
      if(attachment.texture)
        bufferRecord->MarkResourceFrameReferenced(GetResID(attachment.texture), eFrameRef_Read);
      if(attachment.resolveTexture)
        bufferRecord->MarkResourceFrameReferenced(GetResID(attachment.resolveTexture),
                                                  eFrameRef_Read);
    };
    for(const auto &attachment : descriptor.colorAttachments)
      markAttachment(attachment);
    markAttachment(descriptor.depthAttachment);
    markAttachment(descriptor.stencilAttachment);
  }
  else
  {
    // TODO: implement RD MTL replay
    //     GetResourceManager()->AddLiveResource(id, *wrappedMTLLibrary);
  }
  return wrappedMTLRenderCommandEncoder;
}

template <typename SerialiserType>
bool WrappedMTLCommandBuffer::Serialise_presentDrawable(SerialiserType &ser,
                                                        WrappedMTLTexture *presentedImage)
{
  SERIALISE_ELEMENT_LOCAL(CommandBuffer, this);
  SERIALISE_ELEMENT(presentedImage).Important();

  SERIALISE_CHECK_READ_ERRORS();

  if(IsReplayingAndReading() && m_Device->AllowReplayCommands())
  {
    const ResourceId presentedImageId = GetResID(presentedImage);
    m_Device->SetLastPresentedIamge(presentedImageId);
    if(IsLoading(m_State))
    {
      ActionDescription action;
      action.customName = StringFormat::Fmt("presentDrawable(%s)", ToStr(presentedImageId).c_str());
      action.flags |= ActionFlags::Present;
      action.copyDestination = presentedImageId;
      AddAction(action);
    }
  }
  return true;
}

void WrappedMTLCommandBuffer::presentDrawable(MTL::Drawable *drawable)
{
  SERIALISE_TIME_CALL(Unwrap(this)->presentDrawable(drawable));
  RecordPresent(drawable);
}

void WrappedMTLCommandBuffer::presentDrawableAtTime(MTL::Drawable *drawable, double presentationTime)
{
  SERIALISE_TIME_CALL(Unwrap(this)->presentDrawableAtTime(drawable, presentationTime));
  RecordPresent(drawable);
}

void WrappedMTLCommandBuffer::presentDrawableAfterMinimumDuration(MTL::Drawable *drawable,
                                                                  double duration)
{
  SERIALISE_TIME_CALL(Unwrap(this)->presentDrawableAfterMinimumDuration(drawable, duration));
  RecordPresent(drawable);
}

void WrappedMTLCommandBuffer::RecordPresent(MTL::Drawable *drawable)
{
  if(IsCaptureMode(m_State))
  {
    MetalDrawableInfo info = m_Device->UnregisterDrawableInfo(drawable);
    WrappedMTLTexture *presentedImage = info.texture;
    if(presentedImage)
    {
      Chunk *chunk = NULL;
      {
        CACHE_THREAD_SERIALISER();
        SCOPED_SERIALISE_CHUNK(MetalChunk::MTLCommandBuffer_presentDrawable);
        Serialise_presentDrawable(ser, presentedImage);
        chunk = scope.Get();
      }
      MetalResourceRecord *bufferRecord = GetRecord(this);
      bufferRecord->AddChunk(chunk);
      bufferRecord->cmdInfo->presented = true;
      bufferRecord->cmdInfo->outputLayer = info.mtlLayer;
      bufferRecord->cmdInfo->backBuffer = presentedImage;
    }
    else
    {
      RDCERR("Ignoring presentDrawable on untracked MTLDrawable");
    }
  }
  else
  {
    // TODO: implement RD MTL replay
  }
}

template <typename SerialiserType>
bool WrappedMTLCommandBuffer::Serialise_commit(SerialiserType &ser)
{
  SERIALISE_ELEMENT_LOCAL(CommandBuffer, this);

  SERIALISE_CHECK_READ_ERRORS();

  if(IsReplayingAndReading() && CommandBuffer)
  {
    MTL::CommandBuffer *realBuffer = Unwrap(CommandBuffer);
    realBuffer->commit();
    m_Device->TrackReplaySubmission(realBuffer);
  }
  return true;
}

void WrappedMTLCommandBuffer::commit()
{
  if(IsCaptureMode(m_State))
    m_Device->FlushDrawablePresents();
  MTL::CommandBuffer *mtlCommandBuffer = Unwrap(this);
  bool isCapture = IsCaptureMode(m_State);
  // During capture keep the real resource alive
  // It will be released when it is no longer required to be tracked
  if(isCapture)
    mtlCommandBuffer->retain();
  SERIALISE_TIME_CALL(mtlCommandBuffer->commit());
  if(isCapture)
  {
    MetalResourceRecord *bufferRecord = GetRecord(this);
    m_Device->CaptureCmdBufCommit(bufferRecord);
  }
  else
  {
    // TODO: implement RD MTL replay
  }
}

template <typename SerialiserType>
bool WrappedMTLCommandBuffer::Serialise_enqueue(SerialiserType &ser)
{
  SERIALISE_ELEMENT_LOCAL(CommandBuffer, this);

  SERIALISE_CHECK_READ_ERRORS();

  if(IsReplayingAndReading() && CommandBuffer && m_Device->AllowReplayCommands())
    Unwrap(CommandBuffer)->enqueue();
  return true;
}

void WrappedMTLCommandBuffer::enqueue()
{
  SERIALISE_TIME_CALL(Unwrap(this)->enqueue());
  if(IsCaptureMode(m_State))
  {
    Chunk *chunk = NULL;
    {
      CACHE_THREAD_SERIALISER();
      SCOPED_SERIALISE_CHUNK(MetalChunk::MTLCommandBuffer_enqueue);
      Serialise_enqueue(ser);
      chunk = scope.Get();
    }
    MetalResourceRecord *bufferRecord = GetRecord(this);
    bufferRecord->AddChunk(chunk);
    m_Device->CaptureCmdBufEnqueue(bufferRecord);
  }
  else
  {
    // TODO: implement RD MTL replay
  }
}

template <typename SerialiserType>
bool WrappedMTLCommandBuffer::Serialise_waitUntilCompleted(SerialiserType &ser)
{
  SERIALISE_ELEMENT_LOCAL(CommandBuffer, this);

  SERIALISE_CHECK_READ_ERRORS();

  if(IsReplayingAndReading() && CommandBuffer && m_Device->AllowReplayCommands())
    Unwrap(CommandBuffer)->waitUntilCompleted();
  return true;
}

void WrappedMTLCommandBuffer::waitUntilCompleted()
{
  SERIALISE_TIME_CALL(Unwrap(this)->waitUntilCompleted());
  if(IsCaptureMode(m_State))
  {
    if(IsActiveCapturing(m_State))
    {
      Chunk *chunk = NULL;
      {
        CACHE_THREAD_SERIALISER();
        SCOPED_SERIALISE_CHUNK(MetalChunk::MTLCommandBuffer_waitUntilCompleted);
        Serialise_waitUntilCompleted(ser);
        chunk = scope.Get();
      }
      MetalResourceRecord *bufferRecord = GetRecord(this);
      bufferRecord->AddChunk(chunk);
    }
  }
  else
  {
    // TODO: implement RD MTL replay
  }
}

INSTANTIATE_FUNCTION_WITH_RETURN_SERIALISED(WrappedMTLCommandBuffer,
                                            WrappedMTLBlitCommandEncoder *encoder,
                                            blitCommandEncoder);
INSTANTIATE_FUNCTION_WITH_RETURN_SERIALISED(WrappedMTLCommandBuffer,
                                            WrappedMTLRenderCommandEncoder *encoder,
                                            renderCommandEncoderWithDescriptor,
                                            RDMTL::RenderPassDescriptor &descriptor);
INSTANTIATE_FUNCTION_SERIALISED(WrappedMTLCommandBuffer, void, presentDrawable,
                                WrappedMTLTexture *presentedImage);
INSTANTIATE_FUNCTION_SERIALISED(WrappedMTLCommandBuffer, void, commit);
INSTANTIATE_FUNCTION_SERIALISED(WrappedMTLCommandBuffer, void, enqueue);
INSTANTIATE_FUNCTION_SERIALISED(WrappedMTLCommandBuffer, void, waitUntilCompleted);
