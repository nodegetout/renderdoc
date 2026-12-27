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

#include "metal_compute.h"
#include "metal_command_buffer.h"
#include "metal_device.h"
#include "metal_function.h"
#include "metal_replay.h"
#include "metal_texture.h"

WrappedMTLComputePipelineState::WrappedMTLComputePipelineState(MTL::ComputePipelineState *real,
                                                               ResourceId id,
                                                               WrappedMTLDevice *device)
    : WrappedMTLObject(real, id, device, device->GetStateRef())
{
  AllocateObjCBridge(this);
}

WrappedMTLComputeCommandEncoder::WrappedMTLComputeCommandEncoder(MTL::ComputeCommandEncoder *real,
                                                                 ResourceId id,
                                                                 WrappedMTLDevice *device)
    : WrappedMTLObject(real, id, device, device->GetStateRef())
{
  if(real)
    AllocateObjCBridge(this);
}

template <typename SerialiserType>
bool WrappedMTLDevice::Serialise_newComputePipelineStateWithFunction(
    SerialiserType &ser, WrappedMTLComputePipelineState *pipeline, WrappedMTLFunction *function,
    NS::Error **error)
{
  SERIALISE_ELEMENT_LOCAL(ComputePipelineState, GetResID(pipeline))
      .TypedAs("MTLComputePipelineState"_lit);
  SERIALISE_ELEMENT(function).Important();

  SERIALISE_CHECK_READ_ERRORS();

  if(IsReplayingAndReading())
  {
    if(!function)
      return false;

    MTL::ComputePipelineReflection *reflection = NULL;
    NS::Error *pipelineError = NULL;
    MTL::ComputePipelineState *real = Unwrap(this)->newComputePipelineState(
        Unwrap(function), MTL::PipelineOptionArgumentInfo, &reflection, &pipelineError);
    if(!real || !reflection)
    {
      if(real)
        real->release();
      RDCERR("Metal compute pipeline creation or reflection failed: %s",
             pipelineError ? pipelineError->localizedDescription()->utf8String() : "unknown error");
      return false;
    }

    WrappedMTLComputePipelineState *wrapped = NULL;
    GetResourceManager()->WrapResource(ComputePipelineState, real, wrapped);
    NS::Array *arguments = reflection->arguments();
    if(arguments)
    {
      for(NS::UInteger i = 0; i < arguments->count(); i++)
      {
        MTL::Argument *argument = arguments->object<MTL::Argument>(i);
        if(argument->type() != MTL::ArgumentTypeTexture || !argument->active())
          continue;
        for(NS::UInteger element = 0; element < RDCMAX(NS::UInteger(1), argument->arrayLength());
            element++)
          wrapped->textureAccess[argument->index() + element] = argument->access();
      }
    }

    AddResource(ComputePipelineState, ResourceType::PipelineState, "Compute Pipeline State");
    DerivedResource(this, ComputePipelineState);
    DerivedResource(function, ComputePipelineState);
  }
  return true;
}

WrappedMTLComputePipelineState *WrappedMTLDevice::newComputePipelineStateWithFunction(
    WrappedMTLFunction *function, NS::Error **error)
{
  MTL::ComputePipelineState *real = NULL;
  SERIALISE_TIME_CALL(real = Unwrap(this)->newComputePipelineState(Unwrap(function), error));
  return RecordComputePipelineState(real, function);
}

WrappedMTLComputePipelineState *WrappedMTLDevice::RecordComputePipelineState(
    MTL::ComputePipelineState *real, WrappedMTLFunction *function)
{
  if(!real)
    return NULL;

  WrappedMTLComputePipelineState *wrapped = NULL;
  GetResourceManager()->WrapResource(ResourceId(), real, wrapped);
  if(IsCaptureMode(m_State))
  {
    CACHE_THREAD_SERIALISER();
    SCOPED_SERIALISE_CHUNK(MetalChunk::MTLDevice_newComputePipelineStateWithFunction);
    Serialise_newComputePipelineStateWithFunction(ser, wrapped, function, NULL);
    MetalResourceRecord *record = GetResourceManager()->AddResourceRecord(wrapped);
    record->AddChunk(scope.Get());
    if(function)
      record->AddParent(GetRecord(function));
  }
  return wrapped;
}

template <typename SerialiserType>
bool WrappedMTLCommandBuffer::Serialise_computeCommandEncoder(SerialiserType &ser,
                                                              WrappedMTLComputeCommandEncoder *encoder)
{
  SERIALISE_ELEMENT_LOCAL(CommandBuffer, this);
  SERIALISE_ELEMENT_LOCAL(ComputeCommandEncoder, GetResID(encoder))
      .TypedAs("MTLComputeCommandEncoder"_lit);

  SERIALISE_CHECK_READ_ERRORS();

  if(IsReplayingAndReading() && m_Device->AllowReplayCommands())
  {
    if(!CommandBuffer)
      return false;

    MTL::ComputeCommandEncoder *real = Unwrap(CommandBuffer)->computeCommandEncoder();
    if(!real)
      return false;
    real->retain();

    WrappedMTLComputeCommandEncoder *wrapped = NULL;
    GetResourceManager()->WrapResource(ComputeCommandEncoder, real, wrapped);
    wrapped->SetCommandBuffer(CommandBuffer);
  }
  return true;
}

WrappedMTLComputeCommandEncoder *WrappedMTLCommandBuffer::computeCommandEncoder()
{
  MTL::ComputeCommandEncoder *real = NULL;
  SERIALISE_TIME_CALL(real = Unwrap(this)->computeCommandEncoder());
  return RecordComputeCommandEncoder(real, NULL);
}

WrappedMTLComputeCommandEncoder *WrappedMTLCommandBuffer::RecordComputeCommandEncoder(
    MTL::ComputeCommandEncoder *real, const char *unsupportedCall)
{
  if(!real)
    return NULL;

  WrappedMTLComputeCommandEncoder *wrapped = NULL;
  GetResourceManager()->WrapResource(ResourceId(), real, wrapped);
  wrapped->SetCommandBuffer(this);
  if(IsCaptureMode(m_State))
  {
    if(unsupportedCall)
    {
      UnsupportedComputeCall(unsupportedCall);
    }
    else
    {
      CACHE_THREAD_SERIALISER();
      SCOPED_SERIALISE_CHUNK(MetalChunk::MTLCommandBuffer_computeCommandEncoder);
      Serialise_computeCommandEncoder(ser, wrapped);
      GetRecord(this)->AddChunk(scope.Get());
    }
    GetResourceManager()->AddResourceRecord(wrapped);
  }
  return wrapped;
}

template <typename SerialiserType>
bool WrappedMTLCommandBuffer::Serialise_UnsupportedComputeCall(SerialiserType &ser, rdcstr selector)
{
  SERIALISE_ELEMENT(selector).Important();
  SERIALISE_CHECK_READ_ERRORS();

  if(IsReplayingAndReading() && m_Device->AllowReplayCommands())
  {
    RDCERR("Metal compute capture cannot replay %s", selector.c_str());
    return false;
  }
  return true;
}

void WrappedMTLCommandBuffer::UnsupportedComputeCall(rdcstr selector)
{
  if(IsCaptureMode(m_State))
  {
    CACHE_THREAD_SERIALISER();
    SCOPED_SERIALISE_CHUNK(MetalChunk::MTLCommandBuffer_UnsupportedComputeCall);
    Serialise_UnsupportedComputeCall(ser, selector);
    GetRecord(this)->AddChunk(scope.Get());
  }
}

void WrappedMTLComputeCommandEncoder::UnsupportedCall(const char *selector)
{
  m_CommandBuffer->UnsupportedComputeCall(selector);
}

template <typename SerialiserType>
bool WrappedMTLComputeCommandEncoder::Serialise_setComputePipelineState(
    SerialiserType &ser, WrappedMTLComputePipelineState *pipeline)
{
  SERIALISE_ELEMENT_LOCAL(ComputeCommandEncoder, this);
  SERIALISE_ELEMENT(pipeline).Important();
  SERIALISE_CHECK_READ_ERRORS();

  if(IsReplayingAndReading() && m_Device->AllowReplayCommands())
  {
    if(!ComputeCommandEncoder || !pipeline)
      return false;
    Unwrap(ComputeCommandEncoder)->setComputePipelineState(Unwrap(pipeline));
    ComputeCommandEncoder->m_ReplayPipeline = pipeline;
  }
  return true;
}

void WrappedMTLComputeCommandEncoder::setComputePipelineState(WrappedMTLComputePipelineState *pipeline)
{
  SERIALISE_TIME_CALL(Unwrap(this)->setComputePipelineState(Unwrap(pipeline)));
  if(IsCaptureMode(m_State))
  {
    CACHE_THREAD_SERIALISER();
    SCOPED_SERIALISE_CHUNK(MetalChunk::MTLComputeCommandEncoder_setComputePipelineState);
    Serialise_setComputePipelineState(ser, pipeline);
    MetalResourceRecord *record = GetRecord(m_CommandBuffer);
    record->AddChunk(scope.Get());
    record->MarkResourceFrameReferenced(GetResID(pipeline), eFrameRef_Read);
  }
}

template <typename SerialiserType>
bool WrappedMTLComputeCommandEncoder::Serialise_setTexture(SerialiserType &ser,
                                                           WrappedMTLTexture *texture,
                                                           NS::UInteger index)
{
  SERIALISE_ELEMENT_LOCAL(ComputeCommandEncoder, this);
  SERIALISE_ELEMENT(texture).Important();
  SERIALISE_ELEMENT(index);
  SERIALISE_CHECK_READ_ERRORS();

  if(IsReplayingAndReading() && m_Device->AllowReplayCommands())
  {
    if(!ComputeCommandEncoder)
      return false;
    Unwrap(ComputeCommandEncoder)->setTexture(Unwrap(texture), index);
    if(texture)
      ComputeCommandEncoder->m_ReplayTextures[index] = GetResID(texture);
    else
      ComputeCommandEncoder->m_ReplayTextures.erase(index);
  }
  return true;
}

void WrappedMTLComputeCommandEncoder::setTexture(WrappedMTLTexture *texture, NS::UInteger index)
{
  SERIALISE_TIME_CALL(Unwrap(this)->setTexture(Unwrap(texture), index));
  if(IsCaptureMode(m_State))
  {
    CACHE_THREAD_SERIALISER();
    SCOPED_SERIALISE_CHUNK(MetalChunk::MTLComputeCommandEncoder_setTexture);
    Serialise_setTexture(ser, texture, index);
    MetalResourceRecord *record = GetRecord(m_CommandBuffer);
    record->AddChunk(scope.Get());
    // A writable texture may be updated only in part, so preserve its pre-frame contents.
    record->MarkResourceFrameReferenced(GetResID(texture), eFrameRef_ReadBeforeWrite);
  }
}

template <typename SerialiserType>
bool WrappedMTLComputeCommandEncoder::Serialise_dispatchThreadgroups(SerialiserType &ser,
                                                                     MTL::Size groups,
                                                                     MTL::Size threads)
{
  SERIALISE_ELEMENT_LOCAL(ComputeCommandEncoder, this);
  SERIALISE_ELEMENT(groups).Important();
  SERIALISE_ELEMENT(threads).Important();
  SERIALISE_CHECK_READ_ERRORS();

  if(IsReplayingAndReading() && m_Device->AllowReplayCommands())
  {
    if(!ComputeCommandEncoder || !ComputeCommandEncoder->m_ReplayPipeline)
      return false;
    if(m_Device->AllowReplayDraw())
      Unwrap(ComputeCommandEncoder)->dispatchThreadgroups(groups, threads);

    if(IsLoading(m_State))
    {
      ActionDescription action;
      action.flags = ActionFlags::Dispatch;
      action.dispatchDimension = {uint32_t(groups.width), uint32_t(groups.height),
                                  uint32_t(groups.depth)};
      action.dispatchThreadsDimension = {uint32_t(threads.width), uint32_t(threads.height),
                                         uint32_t(threads.depth)};
      AddAction(action);

      MetalComputeDispatch dispatch;
      std::map<ResourceId, ResourceUsage> usage;
      for(const auto &binding : ComputeCommandEncoder->m_ReplayPipeline->textureAccess)
      {
        auto texture = ComputeCommandEncoder->m_ReplayTextures.find(binding.first);
        if(texture == ComputeCommandEncoder->m_ReplayTextures.end())
          continue;
        const bool writable = binding.second != MTL::BindingAccessReadOnly;
        dispatch.bindings.push_back({texture->second, uint32_t(binding.first), writable});
        if(writable || usage.find(texture->second) == usage.end())
          usage[texture->second] =
              writable ? ResourceUsage::CS_RWResource : ResourceUsage::CS_Resource;
      }
      for(const auto &entry : usage)
        m_Device->AddResourceUsage(entry.first, entry.second);
      m_Device->RecordComputeDispatch(std::move(dispatch));
    }
  }
  return true;
}

void WrappedMTLComputeCommandEncoder::dispatchThreadgroups(MTL::Size groups, MTL::Size threads)
{
  SERIALISE_TIME_CALL(Unwrap(this)->dispatchThreadgroups(groups, threads));
  if(IsCaptureMode(m_State))
  {
    CACHE_THREAD_SERIALISER();
    SCOPED_SERIALISE_CHUNK(MetalChunk::MTLComputeCommandEncoder_dispatchThreadgroups);
    Serialise_dispatchThreadgroups(ser, groups, threads);
    GetRecord(m_CommandBuffer)->AddChunk(scope.Get());
  }
}

template <typename SerialiserType>
bool WrappedMTLComputeCommandEncoder::Serialise_endEncoding(SerialiserType &ser)
{
  SERIALISE_ELEMENT_LOCAL(ComputeCommandEncoder, this);
  SERIALISE_CHECK_READ_ERRORS();

  // The encoder can still be open if the selected event is inside the compute pass.
  if(IsReplayingAndReading() && ComputeCommandEncoder)
    Unwrap(ComputeCommandEncoder)->endEncoding();
  return true;
}

void WrappedMTLComputeCommandEncoder::endEncoding()
{
  SERIALISE_TIME_CALL(Unwrap(this)->endEncoding());
  if(IsCaptureMode(m_State))
  {
    CACHE_THREAD_SERIALISER();
    SCOPED_SERIALISE_CHUNK(MetalChunk::MTLComputeCommandEncoder_endEncoding);
    Serialise_endEncoding(ser);
    GetRecord(m_CommandBuffer)->AddChunk(scope.Get());
  }
}

INSTANTIATE_FUNCTION_WITH_RETURN_SERIALISED(WrappedMTLDevice, WrappedMTLComputePipelineState *,
                                            newComputePipelineStateWithFunction,
                                            WrappedMTLFunction *, NS::Error **);
INSTANTIATE_FUNCTION_WITH_RETURN_SERIALISED(WrappedMTLCommandBuffer,
                                            WrappedMTLComputeCommandEncoder *, computeCommandEncoder);
INSTANTIATE_FUNCTION_SERIALISED(WrappedMTLCommandBuffer, void, UnsupportedComputeCall, rdcstr);
INSTANTIATE_FUNCTION_SERIALISED(WrappedMTLComputeCommandEncoder, void, endEncoding);
INSTANTIATE_FUNCTION_SERIALISED(WrappedMTLComputeCommandEncoder, void, setComputePipelineState,
                                WrappedMTLComputePipelineState *);
INSTANTIATE_FUNCTION_SERIALISED(WrappedMTLComputeCommandEncoder, void, setTexture,
                                WrappedMTLTexture *, NS::UInteger);
INSTANTIATE_FUNCTION_SERIALISED(WrappedMTLComputeCommandEncoder, void, dispatchThreadgroups,
                                MTL::Size, MTL::Size);
