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
#include "metal_device.h"
#include "metal_render_command_encoder.h"
#include "metal_types_bridge.h"

#import <objc/runtime.h>

@interface RDocMetalSamplerInfo : NSObject
{
@public
  ResourceId id;
  MTLSamplerDescriptor *descriptor;
}
@end

@implementation RDocMetalSamplerInfo
- (void)dealloc
{
  [descriptor release];
  [super dealloc];
}
@end

namespace
{
char samplerInfoKey;
}

MTL::SamplerState *WrappedMTLDevice::newSamplerState(MTL::SamplerDescriptor *descriptor)
{
  MTL::SamplerState *sampler;
  SERIALISE_TIME_CALL(sampler = Unwrap(this)->newSamplerState(descriptor));
  if(sampler && descriptor && IsCaptureMode(m_State))
  {
    // Keep Metal's real sampler in the application so existing consumers, including
    // argument encoders and bindless GPU resource IDs, see the native object.
    auto *info = [RDocMetalSamplerInfo new];
    info->id = ResourceIDGen::GetNewUniqueID();
    info->descriptor = [(MTLSamplerDescriptor *)descriptor copy];
    objc_setAssociatedObject((id)sampler, &samplerInfoKey, info, OBJC_ASSOCIATION_RETAIN);
    [info release];
  }
  return sampler;
}

MTL::SamplerState *WrappedMTLDevice::GetReplaySampler(ResourceId id,
                                                      MTL::SamplerDescriptor *descriptor)
{
  auto existing = m_ReplaySamplers.find(id);
  if(existing != m_ReplaySamplers.end())
    return existing->second;

  auto *sampler = Unwrap(this)->newSamplerState(descriptor);
  if(sampler)
  {
    m_ReplaySamplers[id] = sampler;
    AddResource(id, ResourceType::Sampler, "Sampler");
    DerivedResource(this, id);
  }
  return sampler;
}

template <typename SerialiserType>
bool WrappedMTLRenderCommandEncoder::Serialise_setFragmentSamplerState(SerialiserType &ser,
                                                                       MTL::SamplerState *sampler,
                                                                       NS::UInteger index)
{
  auto *info =
      sampler ? (RDocMetalSamplerInfo *)objc_getAssociatedObject((id)sampler, &samplerInfoKey) : nil;
  MTLSamplerDescriptor *desc = info ? info->descriptor : nil;

  SERIALISE_ELEMENT_LOCAL(Encoder, this);
  SERIALISE_ELEMENT(index).Important();
  SERIALISE_ELEMENT_LOCAL(HasSampler, sampler != NULL);
  SERIALISE_ELEMENT_LOCAL(Sampler, info ? info->id : ResourceId()).TypedAs("MTLSamplerState"_lit);
  NS::String *Label = (NS::String *)desc.label;
  SERIALISE_ELEMENT(Label);
  SERIALISE_ELEMENT_LOCAL(MinFilter, uint32_t(desc.minFilter));
  SERIALISE_ELEMENT_LOCAL(MagFilter, uint32_t(desc.magFilter));
  SERIALISE_ELEMENT_LOCAL(MipFilter, uint32_t(desc.mipFilter));
  SERIALISE_ELEMENT_LOCAL(MaxAnisotropy, uint64_t(desc.maxAnisotropy));
  SERIALISE_ELEMENT_LOCAL(SAddressMode, uint32_t(desc.sAddressMode));
  SERIALISE_ELEMENT_LOCAL(TAddressMode, uint32_t(desc.tAddressMode));
  SERIALISE_ELEMENT_LOCAL(RAddressMode, uint32_t(desc.rAddressMode));
  SERIALISE_ELEMENT_LOCAL(BorderColor, uint32_t(desc.borderColor));
  SERIALISE_ELEMENT_LOCAL(NormalizedCoordinates, desc.normalizedCoordinates != NO);
  SERIALISE_ELEMENT_LOCAL(LodMinClamp, desc.lodMinClamp);
  SERIALISE_ELEMENT_LOCAL(LodMaxClamp, desc.lodMaxClamp);
  SERIALISE_ELEMENT_LOCAL(LodAverage, desc.lodAverage != NO);
  SERIALISE_ELEMENT_LOCAL(CompareFunction, uint32_t(desc.compareFunction));
  SERIALISE_ELEMENT_LOCAL(SupportArgumentBuffers, desc.supportArgumentBuffers != NO);
  uint32_t reductionMode = 0;
  float lodBias = 0.0f;
  bool descriptorComplete = !sampler || desc != nil;
#if __MAC_OS_X_VERSION_MAX_ALLOWED >= __MAC_26_0
  if(@available(macOS 26.0, *))
  {
    reductionMode = uint32_t(desc.reductionMode);
    lodBias = desc.lodBias;
  }
#else
  // An older SDK cannot read the descriptor completely if it is running on newer Metal.
  if([desc respondsToSelector:NSSelectorFromString(@"reductionMode")])
    descriptorComplete = false;
#endif
  SERIALISE_ELEMENT_LOCAL(ReductionMode, reductionMode);
  SERIALISE_ELEMENT_LOCAL(LodBias, lodBias);
  SERIALISE_ELEMENT_LOCAL(DescriptorComplete, descriptorComplete);

  SERIALISE_CHECK_READ_ERRORS();
  if(IsReplayingAndReading() && m_Device->AllowReplayCommands())
  {
    if(!Encoder)
      return false;
    if(!DescriptorComplete)
    {
      RDCERR("Missing descriptor for bound Metal fragment sampler at index %llu",
             (unsigned long long)index);
      return false;
    }

    MTL::SamplerState *state = NULL;
    if(HasSampler)
    {
      if(Sampler == ResourceId())
        return false;
      MTLSamplerDescriptor *replay = [MTLSamplerDescriptor new];
      replay.label = (NSString *)Label;
      replay.minFilter = MTLSamplerMinMagFilter(MinFilter);
      replay.magFilter = MTLSamplerMinMagFilter(MagFilter);
      replay.mipFilter = MTLSamplerMipFilter(MipFilter);
      replay.maxAnisotropy = NSUInteger(MaxAnisotropy);
      replay.sAddressMode = MTLSamplerAddressMode(SAddressMode);
      replay.tAddressMode = MTLSamplerAddressMode(TAddressMode);
      replay.rAddressMode = MTLSamplerAddressMode(RAddressMode);
      replay.borderColor = MTLSamplerBorderColor(BorderColor);
      replay.normalizedCoordinates = NormalizedCoordinates;
      replay.lodMinClamp = LodMinClamp;
      replay.lodMaxClamp = LodMaxClamp;
      replay.lodAverage = LodAverage;
      replay.compareFunction = MTLCompareFunction(CompareFunction);
      replay.supportArgumentBuffers = SupportArgumentBuffers;
#if __MAC_OS_X_VERSION_MAX_ALLOWED >= __MAC_26_0
      if(@available(macOS 26.0, *))
      {
        replay.reductionMode = MTLSamplerReductionMode(ReductionMode);
        replay.lodBias = LodBias;
      }
      else
#endif
          if(ReductionMode != 0 || LodBias != 0.0f)
      {
        [replay release];
        RDCERR(
            "Replay Metal device does not implement captured sampler reduction mode or LOD bias");
        return false;
      }
      state = m_Device->GetReplaySampler(Sampler, (MTL::SamplerDescriptor *)replay);
      [replay release];
      if(!state)
      {
        RDCERR("Failed to recreate Metal fragment sampler at index %llu", (unsigned long long)index);
        return false;
      }
    }
    Unwrap(Encoder)->setFragmentSamplerState(state, index);
  }
  return true;
}

void WrappedMTLRenderCommandEncoder::setFragmentSamplerState(MTL::SamplerState *sampler,
                                                             NS::UInteger index)
{
  SERIALISE_TIME_CALL(Unwrap(this)->setFragmentSamplerState(sampler, index));
  if(IsCaptureMode(m_State))
  {
    CACHE_THREAD_SERIALISER();
    SCOPED_SERIALISE_CHUNK(MetalChunk::MTLRenderCommandEncoder_setFragmentSamplerState);
    Serialise_setFragmentSamplerState(ser, sampler, index);
    GetRecord(m_CommandBuffer)->AddChunk(scope.Get());
  }
}

INSTANTIATE_FUNCTION_SERIALISED(WrappedMTLRenderCommandEncoder, void, setFragmentSamplerState,
                                MTL::SamplerState *sampler, NS::UInteger index);
