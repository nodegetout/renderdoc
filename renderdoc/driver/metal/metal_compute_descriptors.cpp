#include "metal_replay.h"

rdcarray<DescriptorAccess> MetalReplay::GetDescriptorAccess(uint32_t eventId)
{
  rdcarray<DescriptorAccess> ret;
  auto dispatch = m_ComputeDispatches.find(eventId);
  if(dispatch != m_ComputeDispatches.end())
  {
    for(const MetalComputeBinding &binding : dispatch->second.bindings)
    {
      DescriptorAccess access;
      access.stage = ShaderStage::Compute;
      access.type = binding.writable ? DescriptorType::ReadWriteImage : DescriptorType::Image;
      // Fixed Metal texture slots have no ShaderReflection array index.
      access.index = DescriptorAccess::NoShaderBinding;
      access.arrayElement = binding.index;
      access.descriptorStore = m_ComputeBindingStore;
      access.byteOffset = binding.index;
      access.byteSize = 1;
      ret.push_back(access);
    }
  }
  return ret;
}

rdcarray<Descriptor> MetalReplay::GetDescriptors(ResourceId store,
                                                 const rdcarray<DescriptorRange> &ranges)
{
  rdcarray<Descriptor> ret;
  if(store != m_ComputeBindingStore || store == ResourceId())
    return ret;

  const auto dispatch = m_ComputeDispatches.find(m_BindingEvent);
  for(const DescriptorRange &range : ranges)
  {
    for(uint32_t i = 0; i < range.count; i++)
    {
      Descriptor desc;
      const uint64_t slot = range.offset + uint64_t(i) * range.descriptorSize;
      if(dispatch != m_ComputeDispatches.end())
      {
        for(const MetalComputeBinding &binding : dispatch->second.bindings)
        {
          if(binding.index != slot)
            continue;
          desc.resource = binding.texture;
          desc.type = binding.writable ? DescriptorType::ReadWriteImage : DescriptorType::Image;
          const TextureDescription texture = GetTexture(binding.texture);
          desc.format = texture.format;
          desc.textureType = texture.type;
          desc.numMips = uint8_t(texture.mips);
          desc.numSlices = uint16_t(texture.arraysize);
          break;
        }
      }
      ret.push_back(desc);
    }
  }
  return ret;
}

rdcarray<DescriptorLogicalLocation> MetalReplay::GetDescriptorLocations(
    ResourceId store, const rdcarray<DescriptorRange> &ranges)
{
  rdcarray<DescriptorLogicalLocation> ret;
  if(store != m_ComputeBindingStore || store == ResourceId())
    return ret;

  for(const DescriptorRange &range : ranges)
  {
    for(uint32_t i = 0; i < range.count; i++)
    {
      DescriptorLogicalLocation location;
      location.stageMask = ShaderStageMask::Compute;
      location.fixedBindNumber = range.offset + i * range.descriptorSize;
      location.category = CategoryForDescriptorType(range.type);
      location.logicalBindName = StringFormat::Fmt("texture(%u)", location.fixedBindNumber);
      ret.push_back(location);
    }
  }
  return ret;
}
