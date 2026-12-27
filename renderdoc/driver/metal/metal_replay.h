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

#pragma once

#include "metal_common.h"
#include "metal_output.h"

struct MetalComputeBinding
{
  ResourceId texture;
  uint32_t index;
  bool writable;
};

struct MetalComputeDispatch
{
  rdcarray<MetalComputeBinding> bindings;
};

class MetalReplay : public MetalOutputDriver
{
public:
  ~MetalReplay() override;

  void Shutdown() override;
  IReplayDriver *MakeDummyDriver() override;
  APIProperties GetAPIProperties() override;
  DriverInformation GetDriverInfo() override;
  rdcarray<ResourceDescription> GetResources() override { return m_Resources; }
  rdcarray<TextureDescription> GetTextures() override;
  TextureDescription GetTexture(ResourceId id) override;
  rdcarray<BufferDescription> GetBuffers() override;
  BufferDescription GetBuffer(ResourceId id) override;
  rdcarray<EventUsage> GetUsage(ResourceId id) override;

  void SavePipelineState(uint32_t eventId) override { m_BindingEvent = eventId; }
  rdcarray<DescriptorAccess> GetDescriptorAccess(uint32_t eventId) override;
  rdcarray<Descriptor> GetDescriptors(ResourceId store, const rdcarray<DescriptorRange> &ranges) override;
  rdcarray<DescriptorLogicalLocation> GetDescriptorLocations(
      ResourceId store, const rdcarray<DescriptorRange> &ranges) override;

  RDResult ReadLogInitialisation(RDCFile *rdc, bool storeStructuredBuffers) override;
  void ReplayLog(uint32_t endEventID, ReplayLogType replayType) override;
  FrameRecord GetFrameRecord() override { return m_FrameRecord; }
  SDFile *GetStructuredFile() override { return m_StructuredFile; }
  RDResult FatalErrorCheck() override { return m_FatalError; }

  bool IsRenderOutput(ResourceId id) override;
  MTL::Texture *GetDisplayTexture(ResourceId id) override;
  void GetTextureData(ResourceId tex, const Subresource &sub, const GetTextureDataParams &params,
                      bytebuf &data) override;
  void GetBufferData(ResourceId buff, uint64_t offset, uint64_t len, bytebuf &data) override;
  void PickPixel(ResourceId tex, uint32_t x, uint32_t y, const Subresource &sub,
                 CompType typeCast, float pixel[4]) override;

  ResourceDescription &GetResourceDesc(ResourceId id);

private:
  friend class WrappedMTLDevice;

  RDResult ReplayCapture(bool loading, bool storeStructuredBuffers);
  bool WaitForReplaySubmissions();
  void AddEvent();
  void AddAction(const ActionDescription &action);

  WrappedMTLDevice *m_pDriver = NULL;
  FrameRecord m_FrameRecord;
  SDFile *m_StructuredFile = NULL;
  rdcarray<ResourceDescription> m_Resources;
  std::map<ResourceId, size_t> m_ResourceIdx;
  std::map<ResourceId, rdcarray<EventUsage>> m_Usage;
  std::map<uint32_t, MetalComputeDispatch> m_ComputeDispatches;
  std::map<ResourceId, uint32_t> m_RenderPassEndEvents;

  rdcarray<MTL::CommandBuffer *> m_Submitted;
  rdcarray<APIEvent> m_PendingEvents;
  uint32_t m_EventID = 0;
  uint32_t m_ChunkIndex = 0;
  uint64_t m_ChunkOffset = 0;
  uint32_t m_EndEventID = ~0U;
  ReplayLogType m_ReplayType = eReplay_Full;

  // Metal texture slots are fixed bindings, exposed as a logical descriptor store.
  ResourceId m_ComputeBindingStore;
  uint32_t m_BindingEvent = 0;
  ResourceId m_DeviceID;
  bytebuf m_CaptureData;
  uint64_t m_SectionVersion = 0;
  uint64_t m_TimeBase = 0;
  double m_TimeFrequency = 1.0;
  RDResult m_FatalError;
};
