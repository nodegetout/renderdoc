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

#include "metal_depth_stencil.h"
#include "metal_command_buffer.h"
#include "metal_device.h"
#include "metal_manager.h"
#include "metal_render_command_encoder.h"

struct MetalStencilFace
{
  bool enabled = false;
  uint32_t compare = MTL::CompareFunctionAlways;
  uint32_t stencilFail = MTL::StencilOperationKeep;
  uint32_t depthFail = MTL::StencilOperationKeep;
  uint32_t pass = MTL::StencilOperationKeep;
  uint32_t readMask = ~0U;
  uint32_t writeMask = ~0U;

  MetalStencilFace() = default;
  explicit MetalStencilFace(MTL::StencilDescriptor *face)
  {
    if(face)
    {
      enabled = true;
      compare = uint32_t(face->stencilCompareFunction());
      stencilFail = uint32_t(face->stencilFailureOperation());
      depthFail = uint32_t(face->depthFailureOperation());
      pass = uint32_t(face->depthStencilPassOperation());
      readMask = face->readMask();
      writeMask = face->writeMask();
    }
  }

  MTL::StencilDescriptor *NewDescriptor() const
  {
    if(!enabled)
      return NULL;
    MTL::StencilDescriptor *face = MTL::StencilDescriptor::alloc()->init();
    face->setStencilCompareFunction((MTL::CompareFunction)compare);
    face->setStencilFailureOperation((MTL::StencilOperation)stencilFail);
    face->setDepthFailureOperation((MTL::StencilOperation)depthFail);
    face->setDepthStencilPassOperation((MTL::StencilOperation)pass);
    face->setReadMask(readMask);
    face->setWriteMask(writeMask);
    return face;
  }
};

DECLARE_REFLECTION_STRUCT(MetalStencilFace);
template <typename SerialiserType>
void DoSerialise(SerialiserType &ser, MetalStencilFace &el)
{
  SERIALISE_MEMBER(enabled);
  if(el.enabled)
  {
    SERIALISE_MEMBER(compare);
    SERIALISE_MEMBER(stencilFail);
    SERIALISE_MEMBER(depthFail);
    SERIALISE_MEMBER(pass);
    SERIALISE_MEMBER(readMask);
    SERIALISE_MEMBER(writeMask);
  }
}
INSTANTIATE_SERIALISE_TYPE(MetalStencilFace);

WrappedMTLDepthStencilState::WrappedMTLDepthStencilState(MTL::DepthStencilState *real,
                                                         ResourceId id, WrappedMTLDevice *device)
    : WrappedMTLObject(real, id, device, device->GetStateRef())
{
  if(real && id != ResourceId())
    AllocateObjCBridge(this);
}

template <typename SerialiserType>
bool WrappedMTLDevice::Serialise_newDepthStencilState(SerialiserType &ser,
                                                      WrappedMTLDepthStencilState *state,
                                                      MTL::DepthStencilDescriptor *descriptor)
{
  SERIALISE_ELEMENT_LOCAL(Device, this);
  SERIALISE_ELEMENT_LOCAL(State, GetResID(state)).TypedAs("MTLDepthStencilState"_lit);
  SERIALISE_ELEMENT_LOCAL(depthCompare,
                          descriptor ? uint32_t(descriptor->depthCompareFunction()) : 0);
  SERIALISE_ELEMENT_LOCAL(depthWrite, descriptor && descriptor->depthWriteEnabled());
  SERIALISE_ELEMENT_LOCAL(frontFace,
                          MetalStencilFace(descriptor ? descriptor->frontFaceStencil() : NULL));
  SERIALISE_ELEMENT_LOCAL(backFace,
                          MetalStencilFace(descriptor ? descriptor->backFaceStencil() : NULL));
  SERIALISE_CHECK_READ_ERRORS();
  if(IsReplayingAndReading())
  {
    MTL::DepthStencilDescriptor *desc = MTL::DepthStencilDescriptor::alloc()->init();
    desc->setDepthCompareFunction((MTL::CompareFunction)depthCompare);
    desc->setDepthWriteEnabled(depthWrite);
    MTL::StencilDescriptor *front = frontFace.NewDescriptor();
    MTL::StencilDescriptor *back = backFace.NewDescriptor();
    desc->setFrontFaceStencil(front);
    desc->setBackFaceStencil(back);
    if(front)
      front->release();
    if(back)
      back->release();
    MTL::DepthStencilState *real = Unwrap(this)->newDepthStencilState(desc);
    desc->release();
    if(!real)
      return false;
    WrappedMTLDepthStencilState *wrapped = NULL;
    GetResourceManager()->WrapResource(State, real, wrapped);
    AddResource(State, ResourceType::StateObject, "Depth/stencil state");
    DerivedResource(this, State);
  }
  return true;
}

WrappedMTLDepthStencilState *WrappedMTLDevice::newDepthStencilState(MTL::DepthStencilDescriptor *desc)
{
  MTL::DepthStencilState *real = NULL;
  SERIALISE_TIME_CALL(real = Unwrap(this)->newDepthStencilState(desc));
  if(!real)
    return NULL;
  WrappedMTLDepthStencilState *state = NULL;
  GetResourceManager()->WrapResource(ResourceId(), real, state);
  if(IsCaptureMode(m_State))
  {
    CACHE_THREAD_SERIALISER();
    SCOPED_SERIALISE_CHUNK(MetalChunk::MTLDevice_newDepthStencilStateWithDescriptor);
    Serialise_newDepthStencilState(ser, state, desc);
    GetResourceManager()->AddResourceRecord(state)->AddChunk(scope.Get());
  }
  return state;
}

template <typename SerialiserType>
bool WrappedMTLRenderCommandEncoder::Serialise_setDepthStencilState(SerialiserType &ser,
                                                                    WrappedMTLDepthStencilState *state)
{
  SERIALISE_ELEMENT_LOCAL(Encoder, this);
  SERIALISE_ELEMENT(state).Important();
  SERIALISE_CHECK_READ_ERRORS();
  if(IsReplayingAndReading() && m_Device->AllowReplayCommands())
  {
    if(!Encoder)
      return false;
    Unwrap(Encoder)->setDepthStencilState(Unwrap(state));
  }
  return true;
}

void WrappedMTLRenderCommandEncoder::setDepthStencilState(WrappedMTLDepthStencilState *state)
{
  SERIALISE_TIME_CALL(Unwrap(this)->setDepthStencilState(Unwrap(state)));
  if(IsCaptureMode(m_State))
  {
    CACHE_THREAD_SERIALISER();
    SCOPED_SERIALISE_CHUNK(MetalChunk::MTLRenderCommandEncoder_setDepthStencilState);
    Serialise_setDepthStencilState(ser, state);
    MetalResourceRecord *record = GetRecord(m_CommandBuffer);
    record->AddChunk(scope.Get());
    if(state)
      record->MarkResourceFrameReferenced(GetResID(state), eFrameRef_Read);
  }
}

template <typename SerialiserType>
bool WrappedMTLRenderCommandEncoder::Serialise_setStencilReferences(SerialiserType &ser,
                                                                    uint32_t front, uint32_t back)
{
  SERIALISE_ELEMENT_LOCAL(Encoder, this);
  SERIALISE_ELEMENT(front);
  SERIALISE_ELEMENT(back);
  SERIALISE_CHECK_READ_ERRORS();
  if(IsReplayingAndReading() && m_Device->AllowReplayCommands())
  {
    if(!Encoder)
      return false;
    Unwrap(Encoder)->setStencilReferenceValues(front, back);
  }
  return true;
}

void WrappedMTLRenderCommandEncoder::setStencilReferences(uint32_t front, uint32_t back)
{
  SERIALISE_TIME_CALL(Unwrap(this)->setStencilReferenceValues(front, back));
  if(IsCaptureMode(m_State))
  {
    CACHE_THREAD_SERIALISER();
    SCOPED_SERIALISE_CHUNK(MetalChunk::MTLRenderCommandEncoder_setStencilFrontReferenceValue);
    Serialise_setStencilReferences(ser, front, back);
    GetRecord(m_CommandBuffer)->AddChunk(scope.Get());
  }
}

INSTANTIATE_FUNCTION_WITH_RETURN_SERIALISED(WrappedMTLDevice, WrappedMTLDepthStencilState *,
                                            newDepthStencilState,
                                            MTL::DepthStencilDescriptor *descriptor);
INSTANTIATE_FUNCTION_SERIALISED(WrappedMTLRenderCommandEncoder, void, setDepthStencilState,
                                WrappedMTLDepthStencilState *state);
INSTANTIATE_FUNCTION_SERIALISED(WrappedMTLRenderCommandEncoder, void, setStencilReferences,
                                uint32_t front, uint32_t back);
