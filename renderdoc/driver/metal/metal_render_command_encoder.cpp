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

#include "metal_render_command_encoder.h"
#include "metal_buffer.h"
#include "metal_device.h"
#include "metal_replay.h"
#include "metal_command_buffer.h"
#include "metal_manager.h"
#include "metal_render_pipeline_state.h"
#include "metal_texture.h"

WrappedMTLRenderCommandEncoder::WrappedMTLRenderCommandEncoder(
    MTL::RenderCommandEncoder *realMTLRenderCommandEncoder, ResourceId objId,
    WrappedMTLDevice *wrappedMTLDevice)
    : WrappedMTLObject(realMTLRenderCommandEncoder, objId, wrappedMTLDevice,
                       wrappedMTLDevice->GetStateRef())
{
  if(realMTLRenderCommandEncoder && objId != ResourceId())
    AllocateObjCBridge(this);
}

template <typename SerialiserType>
bool WrappedMTLRenderCommandEncoder::Serialise_setRenderPipelineState(
    SerialiserType &ser, WrappedMTLRenderPipelineState *pipelineState)
{
  SERIALISE_ELEMENT_LOCAL(RenderCommandEncoder, this);
  SERIALISE_ELEMENT(pipelineState).Important();

  SERIALISE_CHECK_READ_ERRORS();

  if(IsReplayingAndReading() && m_Device->AllowReplayCommands())
  {
    if(!RenderCommandEncoder)
      return false;
    if(!pipelineState)
      return false;
    Unwrap(RenderCommandEncoder)->setRenderPipelineState(Unwrap(pipelineState));
  }
  return true;
}

void WrappedMTLRenderCommandEncoder::setRenderPipelineState(WrappedMTLRenderPipelineState *pipelineState)
{
  SERIALISE_TIME_CALL(Unwrap(this)->setRenderPipelineState(Unwrap(pipelineState)));

  if(IsCaptureMode(m_State))
  {
    Chunk *chunk = NULL;
    {
      CACHE_THREAD_SERIALISER();
      SCOPED_SERIALISE_CHUNK(MetalChunk::MTLRenderCommandEncoder_setRenderPipelineState);
      Serialise_setRenderPipelineState(ser, pipelineState);
      chunk = scope.Get();
    }
    MetalResourceRecord *bufferRecord = GetRecord(m_CommandBuffer);
    bufferRecord->AddChunk(chunk);
    bufferRecord->MarkResourceFrameReferenced(GetResID(pipelineState), eFrameRef_Read);
  }
  else
  {
    // TODO: implement RD MTL replay
  }
}

template <typename SerialiserType>
bool WrappedMTLRenderCommandEncoder::Serialise_setVertexBuffer(SerialiserType &ser,
                                                               WrappedMTLBuffer *buffer,
                                                               NS::UInteger offset,
                                                               NS::UInteger index)
{
  SERIALISE_ELEMENT_LOCAL(RenderCommandEncoder, this);
  SERIALISE_ELEMENT(buffer).Important();
  SERIALISE_ELEMENT(offset);
  SERIALISE_ELEMENT(index).Important();

  SERIALISE_CHECK_READ_ERRORS();

  if(IsReplayingAndReading() && m_Device->AllowReplayCommands())
  {
    if(!RenderCommandEncoder)
      return false;
    Unwrap(RenderCommandEncoder)->setVertexBuffer(Unwrap(buffer), offset, index);
  }
  return true;
}

void WrappedMTLRenderCommandEncoder::setVertexBuffer(WrappedMTLBuffer *buffer, NS::UInteger offset,
                                                     NS::UInteger index)
{
  SERIALISE_TIME_CALL(Unwrap(this)->setVertexBuffer(Unwrap(buffer), offset, index));

  if(IsCaptureMode(m_State))
  {
    Chunk *chunk = NULL;
    {
      CACHE_THREAD_SERIALISER();
      SCOPED_SERIALISE_CHUNK(MetalChunk::MTLRenderCommandEncoder_setVertexBuffer);
      Serialise_setVertexBuffer(ser, buffer, offset, index);
      chunk = scope.Get();
    }
    MetalResourceRecord *bufferRecord = GetRecord(m_CommandBuffer);
    bufferRecord->AddChunk(chunk);
    bufferRecord->MarkResourceFrameReferenced(GetResID(buffer), eFrameRef_Read);
  }
  else
  {
    // TODO: implement RD MTL replay
  }
}

template <typename SerialiserType>
bool WrappedMTLRenderCommandEncoder::Serialise_setFragmentBuffer(SerialiserType &ser,
                                                                 WrappedMTLBuffer *buffer,
                                                                 NS::UInteger offset,
                                                                 NS::UInteger index)
{
  SERIALISE_ELEMENT_LOCAL(RenderCommandEncoder, this);
  SERIALISE_ELEMENT(buffer).Important();
  SERIALISE_ELEMENT(offset);
  SERIALISE_ELEMENT(index).Important();

  SERIALISE_CHECK_READ_ERRORS();

  if(IsReplayingAndReading() && m_Device->AllowReplayCommands())
  {
    if(!RenderCommandEncoder)
      return false;
    Unwrap(RenderCommandEncoder)->setFragmentBuffer(Unwrap(buffer), offset, index);
  }
  return true;
}

void WrappedMTLRenderCommandEncoder::setFragmentBuffer(WrappedMTLBuffer *buffer,
                                                       NS::UInteger offset, NS::UInteger index)
{
  SERIALISE_TIME_CALL(Unwrap(this)->setFragmentBuffer(Unwrap(buffer), offset, index));

  if(IsCaptureMode(m_State))
  {
    Chunk *chunk = NULL;
    {
      CACHE_THREAD_SERIALISER();
      SCOPED_SERIALISE_CHUNK(MetalChunk::MTLRenderCommandEncoder_setFragmentBuffer);
      Serialise_setFragmentBuffer(ser, buffer, offset, index);
      chunk = scope.Get();
    }
    MetalResourceRecord *bufferRecord = GetRecord(m_CommandBuffer);
    bufferRecord->AddChunk(chunk);
    bufferRecord->MarkResourceFrameReferenced(GetResID(buffer), eFrameRef_Read);
  }
  else
  {
    // TODO: implement RD MTL replay
  }
}

template <typename SerialiserType>
bool WrappedMTLRenderCommandEncoder::Serialise_setFragmentTexture(SerialiserType &ser,
                                                                  WrappedMTLTexture *texture,
                                                                  NS::UInteger index)
{
  SERIALISE_ELEMENT_LOCAL(RenderCommandEncoder, this);
  SERIALISE_ELEMENT(texture).Important();
  SERIALISE_ELEMENT(index).Important();

  SERIALISE_CHECK_READ_ERRORS();

  if(IsReplayingAndReading() && m_Device->AllowReplayCommands())
  {
    if(!RenderCommandEncoder)
      return false;
    Unwrap(RenderCommandEncoder)->setFragmentTexture(Unwrap(texture), index);
  }
  return true;
}

void WrappedMTLRenderCommandEncoder::setFragmentTexture(WrappedMTLTexture *texture, NS::UInteger index)
{
  SERIALISE_TIME_CALL(Unwrap(this)->setFragmentTexture(Unwrap(texture), index));

  if(IsCaptureMode(m_State))
  {
    Chunk *chunk = NULL;
    {
      CACHE_THREAD_SERIALISER();
      SCOPED_SERIALISE_CHUNK(MetalChunk::MTLRenderCommandEncoder_setFragmentTexture);
      Serialise_setFragmentTexture(ser, texture, index);
      chunk = scope.Get();
    }
    MetalResourceRecord *bufferRecord = GetRecord(m_CommandBuffer);
    bufferRecord->AddChunk(chunk);
    bufferRecord->MarkResourceFrameReferenced(GetResID(texture), eFrameRef_Read);
  }
  else
  {
    // TODO: implement RD MTL replay
  }
}

template <typename SerialiserType>
bool WrappedMTLRenderCommandEncoder::Serialise_setViewport(SerialiserType &ser,
                                                           MTL::Viewport &viewport)
{
  SERIALISE_ELEMENT_LOCAL(RenderCommandEncoder, this);
  SERIALISE_ELEMENT(viewport).Important();

  SERIALISE_CHECK_READ_ERRORS();

  if(IsReplayingAndReading() && m_Device->AllowReplayCommands())
  {
    if(!RenderCommandEncoder)
      return false;
    Unwrap(RenderCommandEncoder)->setViewport(viewport);
  }
  return true;
}

void WrappedMTLRenderCommandEncoder::setViewport(MTL::Viewport &viewport)
{
  SERIALISE_TIME_CALL(Unwrap(this)->setViewport(viewport));

  if(IsCaptureMode(m_State))
  {
    Chunk *chunk = NULL;
    {
      CACHE_THREAD_SERIALISER();
      SCOPED_SERIALISE_CHUNK(MetalChunk::MTLRenderCommandEncoder_setViewport);
      Serialise_setViewport(ser, viewport);
      chunk = scope.Get();
    }
    MetalResourceRecord *bufferRecord = GetRecord(m_CommandBuffer);
    bufferRecord->AddChunk(chunk);
  }
  else
  {
    // TODO: implement RD MTL replay
  }
}

template <typename SerialiserType>
bool WrappedMTLRenderCommandEncoder::Serialise_drawPrimitives(
    SerialiserType &ser, MTL::PrimitiveType primitiveType, NS::UInteger vertexStart,
    NS::UInteger vertexCount, NS::UInteger instanceCount, NS::UInteger baseInstance)
{
  SERIALISE_ELEMENT_LOCAL(RenderCommandEncoder, this);
  SERIALISE_ELEMENT(primitiveType);
  SERIALISE_ELEMENT(vertexStart);
  SERIALISE_ELEMENT(vertexCount).Important();
  SERIALISE_ELEMENT(instanceCount);
  SERIALISE_ELEMENT(baseInstance);

  SERIALISE_CHECK_READ_ERRORS();

  if(IsReplayingAndReading() && m_Device->AllowReplayCommands())
  {
    if(!RenderCommandEncoder)
      return false;
    if(m_Device->AllowReplayDraw())
      Unwrap(RenderCommandEncoder)
          ->drawPrimitives(primitiveType, vertexStart, vertexCount, instanceCount, baseInstance);

    ActionDescription action;
    action.flags = ActionFlags::Drawcall;
    if(instanceCount > 1 || baseInstance != 0)
      action.flags |= ActionFlags::Instanced;
    action.vertexOffset = uint32_t(vertexStart);
    action.numIndices = uint32_t(vertexCount);
    action.numInstances = uint32_t(instanceCount);
    action.instanceOffset = uint32_t(baseInstance);
    action.outputs = RenderCommandEncoder->m_ReplayOutputs;
    action.depthOut = RenderCommandEncoder->m_ReplayDepthOutput;
    AddAction(action);
  }
  return true;
}

void WrappedMTLRenderCommandEncoder::drawPrimitives(MTL::PrimitiveType primitiveType,
                                                    NS::UInteger vertexStart,
                                                    NS::UInteger vertexCount,
                                                    NS::UInteger instanceCount,
                                                    NS::UInteger baseInstance)
{
  SERIALISE_TIME_CALL(Unwrap(this)->drawPrimitives(primitiveType, vertexStart, vertexCount,
                                                   instanceCount, baseInstance));

  if(IsCaptureMode(m_State))
  {
    Chunk *chunk = NULL;
    {
      CACHE_THREAD_SERIALISER();
      SCOPED_SERIALISE_CHUNK(MetalChunk::MTLRenderCommandEncoder_drawPrimitives_instanced);
      Serialise_drawPrimitives(ser, primitiveType, vertexStart, vertexCount, instanceCount,
                               baseInstance);
      chunk = scope.Get();
    }
    MetalResourceRecord *bufferRecord = GetRecord(m_CommandBuffer);
    bufferRecord->AddChunk(chunk);
  }
  else
  {
    // TODO: implement RD MTL replay
  }
}

void WrappedMTLRenderCommandEncoder::drawPrimitives(MTL::PrimitiveType primitiveType,
                                                    NS::UInteger vertexStart,
                                                    NS::UInteger vertexCount)
{
  drawPrimitives(primitiveType, vertexStart, vertexCount, 1, 0);
}

void WrappedMTLRenderCommandEncoder::drawPrimitives(MTL::PrimitiveType primitiveType,
                                                    NS::UInteger vertexStart,
                                                    NS::UInteger vertexCount,
                                                    NS::UInteger instanceCount)
{
  drawPrimitives(primitiveType, vertexStart, vertexCount, instanceCount, 0);
}

template <typename SerialiserType>
bool WrappedMTLRenderCommandEncoder::Serialise_drawIndexedPrimitives(
    SerialiserType &ser, MTL::PrimitiveType primitiveType, NS::UInteger indexCount,
    MTL::IndexType indexType, WrappedMTLBuffer *indexBuffer, NS::UInteger indexBufferOffset,
    NS::UInteger instanceCount, NS::Integer baseVertex, NS::UInteger baseInstance)
{
  SERIALISE_ELEMENT_LOCAL(RenderCommandEncoder, this);
  SERIALISE_ELEMENT(primitiveType);
  SERIALISE_ELEMENT(indexCount).Important();
  SERIALISE_ELEMENT(indexType);
  SERIALISE_ELEMENT(indexBuffer).Important();
  SERIALISE_ELEMENT(indexBufferOffset);
  SERIALISE_ELEMENT(instanceCount);
  SERIALISE_ELEMENT(baseVertex);
  SERIALISE_ELEMENT(baseInstance);

  SERIALISE_CHECK_READ_ERRORS();

  if(IsReplayingAndReading() && m_Device->AllowReplayCommands())
  {
    if(!RenderCommandEncoder || !indexBuffer ||
       (indexType != MTL::IndexTypeUInt16 && indexType != MTL::IndexTypeUInt32))
      return false;

    if(m_Device->AllowReplayDraw())
      Unwrap(RenderCommandEncoder)
          ->drawIndexedPrimitives(primitiveType, indexCount, indexType, Unwrap(indexBuffer),
                                  indexBufferOffset, instanceCount, baseVertex, baseInstance);

    if(IsLoading(m_State))
    {
      ActionDescription action;
      action.flags = ActionFlags::Drawcall | ActionFlags::Indexed;
      if(instanceCount > 1 || baseInstance != 0)
        action.flags |= ActionFlags::Instanced;
      action.numIndices = uint32_t(indexCount);
      action.numInstances = uint32_t(instanceCount);
      action.indexOffset = uint32_t(indexBufferOffset / (indexType == MTL::IndexTypeUInt16 ? 2 : 4));
      action.baseVertex = int32_t(baseVertex);
      action.instanceOffset = uint32_t(baseInstance);
      action.outputs = RenderCommandEncoder->m_ReplayOutputs;
      action.depthOut = RenderCommandEncoder->m_ReplayDepthOutput;
      AddAction(action);
      m_Device->AddResourceUsage(GetResID(indexBuffer), ResourceUsage::IndexBuffer);
    }
  }
  return true;
}

void WrappedMTLRenderCommandEncoder::drawIndexedPrimitives(
    MTL::PrimitiveType primitiveType, NS::UInteger indexCount, MTL::IndexType indexType,
    WrappedMTLBuffer *indexBuffer, NS::UInteger indexBufferOffset, NS::UInteger instanceCount,
    NS::Integer baseVertex, NS::UInteger baseInstance)
{
  SERIALISE_TIME_CALL(Unwrap(this)->drawIndexedPrimitives(primitiveType, indexCount, indexType,
                                                          Unwrap(indexBuffer), indexBufferOffset,
                                                          instanceCount, baseVertex, baseInstance));
  if(IsCaptureMode(m_State))
  {
    CACHE_THREAD_SERIALISER();
    SCOPED_SERIALISE_CHUNK(MetalChunk::MTLRenderCommandEncoder_drawIndexedPrimitives_instanced_base);
    Serialise_drawIndexedPrimitives(ser, primitiveType, indexCount, indexType, indexBuffer,
                                    indexBufferOffset, instanceCount, baseVertex, baseInstance);
    MetalResourceRecord *record = GetRecord(m_CommandBuffer);
    record->AddChunk(scope.Get());
    record->MarkResourceFrameReferenced(GetResID(indexBuffer), eFrameRef_Read);
  }
}

template <typename SerialiserType>
bool WrappedMTLRenderCommandEncoder::Serialise_endEncoding(SerialiserType &ser)
{
  SERIALISE_ELEMENT_LOCAL(RenderCommandEncoder, this);

  SERIALISE_CHECK_READ_ERRORS();

  if(IsReplayingAndReading() && RenderCommandEncoder)
  {
    Unwrap(RenderCommandEncoder)->endEncoding();
    m_Device->RecordReplayRenderPassEnd(GetResID(RenderCommandEncoder));

    ActionDescription action;
    action.customName = "End Render Pass";
    action.flags = ActionFlags::PassBoundary | ActionFlags::EndPass;
    action.outputs = RenderCommandEncoder->m_ReplayOutputs;
    action.depthOut = RenderCommandEncoder->m_ReplayDepthOutput;
    AddAction(action);
  }
  return true;
}

void WrappedMTLRenderCommandEncoder::endEncoding()
{
  SERIALISE_TIME_CALL(Unwrap(this)->endEncoding());

  if(IsCaptureMode(m_State))
  {
    Chunk *chunk = NULL;
    {
      CACHE_THREAD_SERIALISER();
      SCOPED_SERIALISE_CHUNK(MetalChunk::MTLRenderCommandEncoder_endEncoding);
      Serialise_endEncoding(ser);
      chunk = scope.Get();
    }
    MetalResourceRecord *bufferRecord = GetRecord(m_CommandBuffer);
    bufferRecord->AddChunk(chunk);
  }
  else
  {
    // TODO: implement RD MTL replay
  }
}

INSTANTIATE_FUNCTION_SERIALISED(WrappedMTLRenderCommandEncoder, void, endEncoding);
INSTANTIATE_FUNCTION_SERIALISED(WrappedMTLRenderCommandEncoder, void, setRenderPipelineState,
                                WrappedMTLRenderPipelineState *pipelineState);
INSTANTIATE_FUNCTION_SERIALISED(WrappedMTLRenderCommandEncoder, void, setVertexBuffer,
                                WrappedMTLBuffer *buffer, NS::UInteger offset, NS::UInteger index);
INSTANTIATE_FUNCTION_SERIALISED(WrappedMTLRenderCommandEncoder, void, setFragmentBuffer,
                                WrappedMTLBuffer *buffer, NS::UInteger offset, NS::UInteger index);
INSTANTIATE_FUNCTION_SERIALISED(WrappedMTLRenderCommandEncoder, void, setFragmentTexture,
                                WrappedMTLTexture *texture, NS::UInteger index);
INSTANTIATE_FUNCTION_SERIALISED(WrappedMTLRenderCommandEncoder, void, setViewport,
                                MTL::Viewport &viewport);
INSTANTIATE_FUNCTION_SERIALISED(WrappedMTLRenderCommandEncoder, void, drawPrimitives,
                                MTL::PrimitiveType primitiveType, NS::UInteger vertexStart,
                                NS::UInteger vertexCount, NS::UInteger instanceCount,
                                NS::UInteger baseInstance);

INSTANTIATE_FUNCTION_SERIALISED(WrappedMTLRenderCommandEncoder, void, drawIndexedPrimitives,
                                MTL::PrimitiveType primitiveType, NS::UInteger indexCount,
                                MTL::IndexType indexType, WrappedMTLBuffer *indexBuffer,
                                NS::UInteger indexBufferOffset, NS::UInteger instanceCount,
                                NS::Integer baseVertex, NS::UInteger baseInstance);

template <typename SerialiseCall>
void WrappedMTLRenderCommandEncoder::RecordStateCommand(MetalChunk chunk, SerialiseCall serialise)
{
  if(!IsCaptureMode(m_State))
    return;

  CACHE_THREAD_SERIALISER();
  SCOPED_SERIALISE_CHUNK(chunk);
  serialise(ser);
  GetRecord(m_CommandBuffer)->AddChunk(scope.Get());
}

template <typename SerialiserType>
bool WrappedMTLRenderCommandEncoder::Serialise_setColorStoreAction(SerialiserType &ser,
                                                                   MTL::StoreAction storeAction,
                                                                   NS::UInteger colorAttachmentIndex)
{
  SERIALISE_ELEMENT_LOCAL(RenderCommandEncoder, this);
  SERIALISE_ELEMENT(storeAction).Important();
  SERIALISE_ELEMENT(colorAttachmentIndex).Important();
  SERIALISE_CHECK_READ_ERRORS();

  if(IsReplayingAndReading() && m_Device->AllowReplayCommands())
  {
    if(!RenderCommandEncoder)
      return false;
    if(!RenderCommandEncoder->m_ReplayPartialPass)
      Unwrap(RenderCommandEncoder)->setColorStoreAction(storeAction, colorAttachmentIndex);
  }
  return true;
}

void WrappedMTLRenderCommandEncoder::setColorStoreAction(MTL::StoreAction storeAction,
                                                         NS::UInteger colorAttachmentIndex)
{
  SERIALISE_TIME_CALL(Unwrap(this)->setColorStoreAction(storeAction, colorAttachmentIndex));
  RecordStateCommand(MetalChunk::MTLRenderCommandEncoder_setColorStoreAction,
                     [&](WriteSerialiser &ser) {
                       Serialise_setColorStoreAction(ser, storeAction, colorAttachmentIndex);
                     });
}

INSTANTIATE_FUNCTION_SERIALISED(WrappedMTLRenderCommandEncoder, void, setColorStoreAction,
                                MTL::StoreAction, NS::UInteger);

template <typename SerialiserType>
bool WrappedMTLRenderCommandEncoder::Serialise_setDepthStoreAction(SerialiserType &ser,
                                                                   MTL::StoreAction storeAction)
{
  SERIALISE_ELEMENT_LOCAL(RenderCommandEncoder, this);
  SERIALISE_ELEMENT(storeAction).Important();
  SERIALISE_CHECK_READ_ERRORS();

  if(IsReplayingAndReading() && m_Device->AllowReplayCommands())
  {
    if(!RenderCommandEncoder)
      return false;
    if(!RenderCommandEncoder->m_ReplayPartialPass)
      Unwrap(RenderCommandEncoder)->setDepthStoreAction(storeAction);
  }
  return true;
}

void WrappedMTLRenderCommandEncoder::setDepthStoreAction(MTL::StoreAction storeAction)
{
  SERIALISE_TIME_CALL(Unwrap(this)->setDepthStoreAction(storeAction));
  RecordStateCommand(MetalChunk::MTLRenderCommandEncoder_setDepthStoreAction,
                     [&](WriteSerialiser &ser) { Serialise_setDepthStoreAction(ser, storeAction); });
}

INSTANTIATE_FUNCTION_SERIALISED(WrappedMTLRenderCommandEncoder, void, setDepthStoreAction,
                                MTL::StoreAction);

template <typename SerialiserType>
bool WrappedMTLRenderCommandEncoder::Serialise_setStencilStoreAction(SerialiserType &ser,
                                                                     MTL::StoreAction storeAction)
{
  SERIALISE_ELEMENT_LOCAL(RenderCommandEncoder, this);
  SERIALISE_ELEMENT(storeAction).Important();
  SERIALISE_CHECK_READ_ERRORS();

  if(IsReplayingAndReading() && m_Device->AllowReplayCommands())
  {
    if(!RenderCommandEncoder)
      return false;
    if(!RenderCommandEncoder->m_ReplayPartialPass)
      Unwrap(RenderCommandEncoder)->setStencilStoreAction(storeAction);
  }
  return true;
}

void WrappedMTLRenderCommandEncoder::setStencilStoreAction(MTL::StoreAction storeAction)
{
  SERIALISE_TIME_CALL(Unwrap(this)->setStencilStoreAction(storeAction));
  RecordStateCommand(
      MetalChunk::MTLRenderCommandEncoder_setStencilStoreAction,
      [&](WriteSerialiser &ser) { Serialise_setStencilStoreAction(ser, storeAction); });
}

INSTANTIATE_FUNCTION_SERIALISED(WrappedMTLRenderCommandEncoder, void, setStencilStoreAction,
                                MTL::StoreAction);

template <typename SerialiserType>
bool WrappedMTLRenderCommandEncoder::Serialise_setColorStoreActionOptions(
    SerialiserType &ser, MTL::StoreActionOptions storeActionOptions, NS::UInteger colorAttachmentIndex)
{
  SERIALISE_ELEMENT_LOCAL(RenderCommandEncoder, this);
  SERIALISE_ELEMENT(storeActionOptions).Important();
  SERIALISE_ELEMENT(colorAttachmentIndex).Important();
  SERIALISE_CHECK_READ_ERRORS();

  if(IsReplayingAndReading() && m_Device->AllowReplayCommands())
  {
    if(!RenderCommandEncoder)
      return false;
    Unwrap(RenderCommandEncoder)->setColorStoreActionOptions(storeActionOptions, colorAttachmentIndex);
  }
  return true;
}

void WrappedMTLRenderCommandEncoder::setColorStoreActionOptions(
    MTL::StoreActionOptions storeActionOptions, NS::UInteger colorAttachmentIndex)
{
  SERIALISE_TIME_CALL(
      Unwrap(this)->setColorStoreActionOptions(storeActionOptions, colorAttachmentIndex));
  RecordStateCommand(
      MetalChunk::MTLRenderCommandEncoder_setColorStoreActionOptions, [&](WriteSerialiser &ser) {
        Serialise_setColorStoreActionOptions(ser, storeActionOptions, colorAttachmentIndex);
      });
}

INSTANTIATE_FUNCTION_SERIALISED(WrappedMTLRenderCommandEncoder, void, setColorStoreActionOptions,
                                MTL::StoreActionOptions, NS::UInteger);

template <typename SerialiserType>
bool WrappedMTLRenderCommandEncoder::Serialise_setDepthStoreActionOptions(
    SerialiserType &ser, MTL::StoreActionOptions storeActionOptions)
{
  SERIALISE_ELEMENT_LOCAL(RenderCommandEncoder, this);
  SERIALISE_ELEMENT(storeActionOptions).Important();
  SERIALISE_CHECK_READ_ERRORS();

  if(IsReplayingAndReading() && m_Device->AllowReplayCommands())
  {
    if(!RenderCommandEncoder)
      return false;
    Unwrap(RenderCommandEncoder)->setDepthStoreActionOptions(storeActionOptions);
  }
  return true;
}

void WrappedMTLRenderCommandEncoder::setDepthStoreActionOptions(MTL::StoreActionOptions storeActionOptions)
{
  SERIALISE_TIME_CALL(Unwrap(this)->setDepthStoreActionOptions(storeActionOptions));
  RecordStateCommand(
      MetalChunk::MTLRenderCommandEncoder_setDepthStoreActionOptions,
      [&](WriteSerialiser &ser) { Serialise_setDepthStoreActionOptions(ser, storeActionOptions); });
}

INSTANTIATE_FUNCTION_SERIALISED(WrappedMTLRenderCommandEncoder, void, setDepthStoreActionOptions,
                                MTL::StoreActionOptions);

template <typename SerialiserType>
bool WrappedMTLRenderCommandEncoder::Serialise_setStencilStoreActionOptions(
    SerialiserType &ser, MTL::StoreActionOptions storeActionOptions)
{
  SERIALISE_ELEMENT_LOCAL(RenderCommandEncoder, this);
  SERIALISE_ELEMENT(storeActionOptions).Important();
  SERIALISE_CHECK_READ_ERRORS();

  if(IsReplayingAndReading() && m_Device->AllowReplayCommands())
  {
    if(!RenderCommandEncoder)
      return false;
    Unwrap(RenderCommandEncoder)->setStencilStoreActionOptions(storeActionOptions);
  }
  return true;
}

void WrappedMTLRenderCommandEncoder::setStencilStoreActionOptions(
    MTL::StoreActionOptions storeActionOptions)
{
  SERIALISE_TIME_CALL(Unwrap(this)->setStencilStoreActionOptions(storeActionOptions));
  RecordStateCommand(MetalChunk::MTLRenderCommandEncoder_setStencilStoreActionOptions,
                     [&](WriteSerialiser &ser) {
                       Serialise_setStencilStoreActionOptions(ser, storeActionOptions);
                     });
}

INSTANTIATE_FUNCTION_SERIALISED(WrappedMTLRenderCommandEncoder, void, setStencilStoreActionOptions,
                                MTL::StoreActionOptions);

template <typename SerialiserType>
bool WrappedMTLRenderCommandEncoder::Serialise_setFrontFacingWinding(SerialiserType &ser,
                                                                     MTL::Winding frontFacingWinding)
{
  SERIALISE_ELEMENT_LOCAL(RenderCommandEncoder, this);
  SERIALISE_ELEMENT(frontFacingWinding).Important();
  SERIALISE_CHECK_READ_ERRORS();

  if(IsReplayingAndReading() && m_Device->AllowReplayCommands())
  {
    if(!RenderCommandEncoder)
      return false;
    Unwrap(RenderCommandEncoder)->setFrontFacingWinding(frontFacingWinding);
  }
  return true;
}

void WrappedMTLRenderCommandEncoder::setFrontFacingWinding(MTL::Winding frontFacingWinding)
{
  SERIALISE_TIME_CALL(Unwrap(this)->setFrontFacingWinding(frontFacingWinding));
  RecordStateCommand(
      MetalChunk::MTLRenderCommandEncoder_setFrontFacingWinding,
      [&](WriteSerialiser &ser) { Serialise_setFrontFacingWinding(ser, frontFacingWinding); });
}

INSTANTIATE_FUNCTION_SERIALISED(WrappedMTLRenderCommandEncoder, void, setFrontFacingWinding,
                                MTL::Winding);

template <typename SerialiserType>
bool WrappedMTLRenderCommandEncoder::Serialise_setCullMode(SerialiserType &ser, MTL::CullMode cullMode)
{
  SERIALISE_ELEMENT_LOCAL(RenderCommandEncoder, this);
  SERIALISE_ELEMENT(cullMode).Important();
  SERIALISE_CHECK_READ_ERRORS();

  if(IsReplayingAndReading() && m_Device->AllowReplayCommands())
  {
    if(!RenderCommandEncoder)
      return false;
    Unwrap(RenderCommandEncoder)->setCullMode(cullMode);
  }
  return true;
}

void WrappedMTLRenderCommandEncoder::setCullMode(MTL::CullMode cullMode)
{
  SERIALISE_TIME_CALL(Unwrap(this)->setCullMode(cullMode));
  RecordStateCommand(MetalChunk::MTLRenderCommandEncoder_setCullMode,
                     [&](WriteSerialiser &ser) { Serialise_setCullMode(ser, cullMode); });
}

INSTANTIATE_FUNCTION_SERIALISED(WrappedMTLRenderCommandEncoder, void, setCullMode, MTL::CullMode);

template <typename SerialiserType>
bool WrappedMTLRenderCommandEncoder::Serialise_setDepthClipMode(SerialiserType &ser,
                                                                MTL::DepthClipMode depthClipMode)
{
  SERIALISE_ELEMENT_LOCAL(RenderCommandEncoder, this);
  SERIALISE_ELEMENT(depthClipMode).Important();
  SERIALISE_CHECK_READ_ERRORS();

  if(IsReplayingAndReading() && m_Device->AllowReplayCommands())
  {
    if(!RenderCommandEncoder)
      return false;
    Unwrap(RenderCommandEncoder)->setDepthClipMode(depthClipMode);
  }
  return true;
}

void WrappedMTLRenderCommandEncoder::setDepthClipMode(MTL::DepthClipMode depthClipMode)
{
  SERIALISE_TIME_CALL(Unwrap(this)->setDepthClipMode(depthClipMode));
  RecordStateCommand(MetalChunk::MTLRenderCommandEncoder_setDepthClipMode,
                     [&](WriteSerialiser &ser) { Serialise_setDepthClipMode(ser, depthClipMode); });
}

INSTANTIATE_FUNCTION_SERIALISED(WrappedMTLRenderCommandEncoder, void, setDepthClipMode,
                                MTL::DepthClipMode);

template <typename SerialiserType>
bool WrappedMTLRenderCommandEncoder::Serialise_setDepthBias(SerialiserType &ser, float depthBias,
                                                            float slopeScale, float clamp)
{
  SERIALISE_ELEMENT_LOCAL(RenderCommandEncoder, this);
  SERIALISE_ELEMENT(depthBias).Important();
  SERIALISE_ELEMENT(slopeScale).Important();
  SERIALISE_ELEMENT(clamp).Important();
  SERIALISE_CHECK_READ_ERRORS();

  if(IsReplayingAndReading() && m_Device->AllowReplayCommands())
  {
    if(!RenderCommandEncoder)
      return false;
    Unwrap(RenderCommandEncoder)->setDepthBias(depthBias, slopeScale, clamp);
  }
  return true;
}

void WrappedMTLRenderCommandEncoder::setDepthBias(float depthBias, float slopeScale, float clamp)
{
  SERIALISE_TIME_CALL(Unwrap(this)->setDepthBias(depthBias, slopeScale, clamp));
  RecordStateCommand(MetalChunk::MTLRenderCommandEncoder_setDepthBias, [&](WriteSerialiser &ser) {
    Serialise_setDepthBias(ser, depthBias, slopeScale, clamp);
  });
}

INSTANTIATE_FUNCTION_SERIALISED(WrappedMTLRenderCommandEncoder, void, setDepthBias, float, float,
                                float);

template <typename SerialiserType>
bool WrappedMTLRenderCommandEncoder::Serialise_setTriangleFillMode(SerialiserType &ser,
                                                                   MTL::TriangleFillMode fillMode)
{
  SERIALISE_ELEMENT_LOCAL(RenderCommandEncoder, this);
  SERIALISE_ELEMENT(fillMode).Important();
  SERIALISE_CHECK_READ_ERRORS();

  if(IsReplayingAndReading() && m_Device->AllowReplayCommands())
  {
    if(!RenderCommandEncoder)
      return false;
    Unwrap(RenderCommandEncoder)->setTriangleFillMode(fillMode);
  }
  return true;
}

void WrappedMTLRenderCommandEncoder::setTriangleFillMode(MTL::TriangleFillMode fillMode)
{
  SERIALISE_TIME_CALL(Unwrap(this)->setTriangleFillMode(fillMode));
  RecordStateCommand(MetalChunk::MTLRenderCommandEncoder_setTriangleFillMode,
                     [&](WriteSerialiser &ser) { Serialise_setTriangleFillMode(ser, fillMode); });
}

INSTANTIATE_FUNCTION_SERIALISED(WrappedMTLRenderCommandEncoder, void, setTriangleFillMode,
                                MTL::TriangleFillMode);

template <typename SerialiserType>
bool WrappedMTLRenderCommandEncoder::Serialise_setVertexBufferOffset(SerialiserType &ser,
                                                                     NS::UInteger offset,
                                                                     NS::UInteger index)
{
  SERIALISE_ELEMENT_LOCAL(RenderCommandEncoder, this);
  SERIALISE_ELEMENT(offset).Important();
  SERIALISE_ELEMENT(index).Important();
  SERIALISE_CHECK_READ_ERRORS();

  if(IsReplayingAndReading() && m_Device->AllowReplayCommands())
  {
    if(!RenderCommandEncoder)
      return false;
    Unwrap(RenderCommandEncoder)->setVertexBufferOffset(offset, index);
  }
  return true;
}

void WrappedMTLRenderCommandEncoder::setVertexBufferOffset(NS::UInteger offset, NS::UInteger index)
{
  SERIALISE_TIME_CALL(Unwrap(this)->setVertexBufferOffset(offset, index));
  RecordStateCommand(
      MetalChunk::MTLRenderCommandEncoder_setVertexBufferOffset,
      [&](WriteSerialiser &ser) { Serialise_setVertexBufferOffset(ser, offset, index); });
}

INSTANTIATE_FUNCTION_SERIALISED(WrappedMTLRenderCommandEncoder, void, setVertexBufferOffset,
                                NS::UInteger, NS::UInteger);

template <typename SerialiserType>
bool WrappedMTLRenderCommandEncoder::Serialise_setFragmentBufferOffset(SerialiserType &ser,
                                                                       NS::UInteger offset,
                                                                       NS::UInteger index)
{
  SERIALISE_ELEMENT_LOCAL(RenderCommandEncoder, this);
  SERIALISE_ELEMENT(offset).Important();
  SERIALISE_ELEMENT(index).Important();
  SERIALISE_CHECK_READ_ERRORS();

  if(IsReplayingAndReading() && m_Device->AllowReplayCommands())
  {
    if(!RenderCommandEncoder)
      return false;
    Unwrap(RenderCommandEncoder)->setFragmentBufferOffset(offset, index);
  }
  return true;
}

void WrappedMTLRenderCommandEncoder::setFragmentBufferOffset(NS::UInteger offset, NS::UInteger index)
{
  SERIALISE_TIME_CALL(Unwrap(this)->setFragmentBufferOffset(offset, index));
  RecordStateCommand(
      MetalChunk::MTLRenderCommandEncoder_setFragmentBufferOffset,
      [&](WriteSerialiser &ser) { Serialise_setFragmentBufferOffset(ser, offset, index); });
}

INSTANTIATE_FUNCTION_SERIALISED(WrappedMTLRenderCommandEncoder, void, setFragmentBufferOffset,
                                NS::UInteger, NS::UInteger);

template <typename SerialiserType>
bool WrappedMTLRenderCommandEncoder::Serialise_setScissorRect(SerialiserType &ser,
                                                              MTL::ScissorRect rect)
{
  SERIALISE_ELEMENT_LOCAL(RenderCommandEncoder, this);
  SERIALISE_ELEMENT_LOCAL(x, rect.x);
  SERIALISE_ELEMENT_LOCAL(y, rect.y);
  SERIALISE_ELEMENT_LOCAL(width, rect.width);
  SERIALISE_ELEMENT_LOCAL(height, rect.height);
  SERIALISE_CHECK_READ_ERRORS();
  if(ser.IsReading())
    rect = {x, y, width, height};

  if(IsReplayingAndReading() && m_Device->AllowReplayCommands())
  {
    if(!RenderCommandEncoder)
      return false;
    Unwrap(RenderCommandEncoder)->setScissorRect(rect);
  }
  return true;
}

void WrappedMTLRenderCommandEncoder::setScissorRect(MTL::ScissorRect rect)
{
  SERIALISE_TIME_CALL(Unwrap(this)->setScissorRect(rect));
  RecordStateCommand(MetalChunk::MTLRenderCommandEncoder_setScissorRect,
                     [&](WriteSerialiser &ser) { Serialise_setScissorRect(ser, rect); });
}

INSTANTIATE_FUNCTION_SERIALISED(WrappedMTLRenderCommandEncoder, void, setScissorRect,
                                MTL::ScissorRect);

template <typename SerialiserType>
bool WrappedMTLRenderCommandEncoder::Serialise_setBlendColor(SerialiserType &ser, float red,
                                                             float green, float blue, float alpha)
{
  SERIALISE_ELEMENT_LOCAL(RenderCommandEncoder, this);
  SERIALISE_ELEMENT(red).Important();
  SERIALISE_ELEMENT(green).Important();
  SERIALISE_ELEMENT(blue).Important();
  SERIALISE_ELEMENT(alpha).Important();
  SERIALISE_CHECK_READ_ERRORS();

  if(IsReplayingAndReading() && m_Device->AllowReplayCommands())
  {
    if(!RenderCommandEncoder)
      return false;
    Unwrap(RenderCommandEncoder)->setBlendColor(red, green, blue, alpha);
  }
  return true;
}

void WrappedMTLRenderCommandEncoder::setBlendColor(float red, float green, float blue, float alpha)
{
  SERIALISE_TIME_CALL(Unwrap(this)->setBlendColor(red, green, blue, alpha));
  RecordStateCommand(MetalChunk::MTLRenderCommandEncoder_setBlendColor, [&](WriteSerialiser &ser) {
    Serialise_setBlendColor(ser, red, green, blue, alpha);
  });
}

INSTANTIATE_FUNCTION_SERIALISED(WrappedMTLRenderCommandEncoder, void, setBlendColor, float, float,
                                float, float);

template <typename SerialiserType>
bool WrappedMTLRenderCommandEncoder::Serialise_setVertexBytes(SerialiserType &ser, bytebuf &bytes,
                                                              NS::UInteger index)
{
  SERIALISE_ELEMENT_LOCAL(RenderCommandEncoder, this);
  SERIALISE_ELEMENT(bytes).Important();
  SERIALISE_ELEMENT(index).Important();
  SERIALISE_CHECK_READ_ERRORS();

  if(IsReplayingAndReading() && m_Device->AllowReplayCommands())
  {
    if(!RenderCommandEncoder)
      return false;
    Unwrap(RenderCommandEncoder)->setVertexBytes(bytes.data(), bytes.size(), index);
  }
  return true;
}

void WrappedMTLRenderCommandEncoder::setVertexBytes(const void *bytes, NS::UInteger length,
                                                    NS::UInteger index)
{
  SERIALISE_TIME_CALL(Unwrap(this)->setVertexBytes(bytes, length, index));
  RecordStateCommand(MetalChunk::MTLRenderCommandEncoder_setVertexBytes, [&](WriteSerialiser &ser) {
    bytebuf data((const byte *)bytes, length);
    Serialise_setVertexBytes(ser, data, index);
  });
}

INSTANTIATE_FUNCTION_SERIALISED(WrappedMTLRenderCommandEncoder, void, setVertexBytes, bytebuf &,
                                NS::UInteger);

template <typename SerialiserType>
bool WrappedMTLRenderCommandEncoder::Serialise_setFragmentBytes(SerialiserType &ser, bytebuf &bytes,
                                                                NS::UInteger index)
{
  SERIALISE_ELEMENT_LOCAL(RenderCommandEncoder, this);
  SERIALISE_ELEMENT(bytes).Important();
  SERIALISE_ELEMENT(index).Important();
  SERIALISE_CHECK_READ_ERRORS();

  if(IsReplayingAndReading() && m_Device->AllowReplayCommands())
  {
    if(!RenderCommandEncoder)
      return false;
    Unwrap(RenderCommandEncoder)->setFragmentBytes(bytes.data(), bytes.size(), index);
  }
  return true;
}

void WrappedMTLRenderCommandEncoder::setFragmentBytes(const void *bytes, NS::UInteger length,
                                                      NS::UInteger index)
{
  SERIALISE_TIME_CALL(Unwrap(this)->setFragmentBytes(bytes, length, index));
  RecordStateCommand(MetalChunk::MTLRenderCommandEncoder_setFragmentBytes, [&](WriteSerialiser &ser) {
    bytebuf data((const byte *)bytes, length);
    Serialise_setFragmentBytes(ser, data, index);
  });
}

INSTANTIATE_FUNCTION_SERIALISED(WrappedMTLRenderCommandEncoder, void, setFragmentBytes, bytebuf &,
                                NS::UInteger);
