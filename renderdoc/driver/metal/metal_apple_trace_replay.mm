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

#import <Foundation/Foundation.h>
#import <Metal/Metal.h>
#include <chrono>
#include <poll.h>
#include <signal.h>

#define NSView RenderDocViewHandle
#define CALayer RenderDocLayerHandle
#include "maths/formatpacking.h"
#include "metal_apple_trace.h"
#include "metal_common.h"
#include "metal_output.h"
#include "serialise/rdcfile.h"
#include "stb/stb_image.h"
#undef CALayer
#undef NSView

namespace
{
NSArray *RunDebugger(NSArray<NSString *> *arguments, NSUInteger *session = nullptr)
{
  NSTask *task = [[[NSTask alloc] init] autorelease];
  task.executableURL = [NSURL fileURLWithPath:@"/usr/bin/gpudebug"];
  task.arguments = arguments;
  NSPipe *output = [NSPipe pipe];
  task.standardOutput = output;
  task.standardError = [NSFileHandle fileHandleWithNullDevice];
  NSError *launchError = nil;
  if(![task launchAndReturnError:&launchError])
  {
    RDCWARN("Could not launch Apple GPU debugger: %s", launchError.localizedDescription.UTF8String);
    return @[];
  }

  NSMutableData *data = [NSMutableData data];
  int fd = output.fileHandleForReading.fileDescriptor;
  const auto deadline = std::chrono::steady_clock::now() + std::chrono::minutes(2);
  bool complete = false;
  while(std::chrono::steady_clock::now() < deadline && data.length < 64 * 1024 * 1024)
  {
    pollfd channel = {fd, POLLIN, 0};
    const int ready = poll(&channel, 1, 100);
    if(ready == 0 || (ready < 0 && errno == EINTR))
      continue;
    if(ready < 0)
      break;
    char bytes[8192];
    const ssize_t count = read(fd, bytes, sizeof(bytes));
    if(count < 0 && errno == EINTR)
      continue;
    if(count <= 0)
    {
      complete = count == 0;
      break;
    }
    [data appendBytes:bytes length:NSUInteger(count)];
  }
  if(!complete && task.running)
    kill(task.processIdentifier, SIGKILL);
  [task waitUntilExit];
  if(!complete)
    RDCWARN("Apple GPU debugger did not complete within its time or output limit");
  else if(task.terminationStatus != 0)
    RDCWARN("Apple GPU debugger exited with status %d", task.terminationStatus);
  NSString *raw = [[[NSString alloc] initWithData:data encoding:NSUTF8StringEncoding] autorelease];
  NSMutableArray *objects = [NSMutableArray array];
  NSMutableString *document = nil;
  for(NSString *line in [raw componentsSeparatedByString:@"\n"])
  {
    if(session && [line hasPrefix:@"Session "])
      *session = [[line substringFromIndex:8] integerValue];
    if(!document && [line hasPrefix:@"{"])
      document = [NSMutableString string];
    if(!document)
      continue;
    [document appendString:line];
    if([line hasSuffix:@"}"])
    {
      id object =
          [NSJSONSerialization JSONObjectWithData:[document dataUsingEncoding:NSUTF8StringEncoding]
                                          options:0
                                            error:nil];
      if([object isKindOfClass:[NSDictionary class]])
        [objects addObject:object];
      if(object || [line isEqualToString:@"}"])
        document = nil;
    }
  }
  return objects;
}

NSString *Value(NSDictionary *row, NSUInteger index)
{
  NSArray *values = row[@"values"];
  if(index >= values.count || ![values[index] isKindOfClass:[NSDictionary class]])
    return @"";
  NSString *value = values[index][@"value"];
  return [value isKindOfClass:[NSString class]] ? value : @"";
}

NSString *Join(NSString *left, NSString *right)
{
  return [NSString stringWithFormat:@"%@/%@", left, right];
}

rdcstr ToRDC(NSString *value)
{
  return value.UTF8String ?: "";
}

NSString *ToNS(const rdcstr &value)
{
  return [NSString stringWithUTF8String:value.c_str()];
}

bool IsSegment(NSString *name)
{
  if(name.length == 0)
    return false;
  NSCharacterSet *allowed =
      [NSCharacterSet characterSetWithCharactersInString:
          @"ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789[]_"];
  return [name rangeOfCharacterFromSet:allowed.invertedSet].location == NSNotFound;
}

class AppleTraceReplay : public MetalOutputDriver
{
public:
  ~AppleTraceReplay() override
  {
    @autoreleasepool
    {
      if(m_Session)
        RunDebugger(@[@"--terminate", @(m_Session).stringValue]);
      if(!m_WorkDir.empty())
        [[NSFileManager defaultManager] removeItemAtPath:ToNS(m_WorkDir) error:nil];
      [m_Display release];
    }
    delete m_Structured;
  }

  void Shutdown() override { delete this; }
  IReplayDriver *MakeDummyDriver() override
  {
    auto *dummy = new DummyDriver(this, m_Shaders, m_Structured, {});
    m_Structured = new SDFile();
    return dummy;
  }
  APIProperties GetAPIProperties() override
  {
    APIProperties properties;
    properties.pipelineType = properties.localRenderer = GraphicsAPI::Metal;
    return properties;
  }
  DriverInformation GetDriverInfo() override { return {}; }
  FrameRecord GetFrameRecord() override { return m_Frame; }
  SDFile *GetStructuredFile() override { return m_Structured; }
  rdcarray<ResourceDescription> GetResources() override { return m_Resources; }
  rdcarray<TextureDescription> GetTextures() override
  {
    rdcarray<TextureDescription> result;
    for(const auto &texture : m_Textures)
      result.push_back(texture.second);
    return result;
  }
  TextureDescription GetTexture(ResourceId id) override
  {
    auto texture = m_Textures.find(id);
    return texture == m_Textures.end() ? TextureDescription{} : texture->second;
  }
  rdcarray<BufferDescription> GetBuffers() override
  {
    rdcarray<BufferDescription> result;
    for(const auto &buffer : m_Buffers)
      result.push_back(buffer.second);
    return result;
  }
  BufferDescription GetBuffer(ResourceId id) override
  {
    auto buffer = m_Buffers.find(id);
    return buffer == m_Buffers.end() ? BufferDescription{} : buffer->second;
  }
  rdcarray<EventUsage> GetUsage(ResourceId id) override { return m_Usage[id]; }
  bool IsRenderOutput(ResourceId id) override
  {
    auto event = m_Events.find(m_Selected);
    return event != m_Events.end() && event->second.outputs.count(id) != 0;
  }

  void SavePipelineState(uint32_t eventId) override { m_BindingEvent = eventId; }

  rdcarray<DescriptorAccess> GetDescriptorAccess(uint32_t eventId) override
  {
    rdcarray<DescriptorAccess> accesses;
    auto event = m_Events.find(eventId);
    if(event != m_Events.end())
      for(const Binding &binding : event->second.bindings)
        accesses.push_back(binding.access);
    return accesses;
  }

  rdcarray<Descriptor> GetDescriptors(ResourceId store,
                                      const rdcarray<DescriptorRange> &ranges) override
  {
    rdcarray<Descriptor> descriptors;
    auto event = m_Events.find(m_BindingEvent);
    if(store != m_DescriptorStore || event == m_Events.end())
      return descriptors;
    for(const DescriptorRange &range : ranges)
      for(uint32_t i = 0; i < range.count; ++i)
      {
        Descriptor descriptor;
        uint64_t slot = range.offset + uint64_t(i) * range.descriptorSize;
        if(slot < event->second.bindings.size())
        {
          const Binding &binding = event->second.bindings[size_t(slot)];
          const TextureDescription desc = GetTexture(binding.resource);
          descriptor.resource = binding.resource;
          descriptor.type = binding.access.type;
          descriptor.format = desc.format;
          descriptor.textureType = desc.type;
          descriptor.numMips = uint8_t(desc.mips);
          descriptor.numSlices = uint16_t(desc.arraysize);
        }
        descriptors.push_back(descriptor);
      }
    return descriptors;
  }

  rdcarray<DescriptorLogicalLocation> GetDescriptorLocations(
      ResourceId store, const rdcarray<DescriptorRange> &ranges) override
  {
    rdcarray<DescriptorLogicalLocation> locations;
    auto event = m_Events.find(m_BindingEvent);
    if(store != m_DescriptorStore || event == m_Events.end())
      return locations;
    for(const DescriptorRange &range : ranges)
      for(uint32_t i = 0; i < range.count; ++i)
      {
        DescriptorLogicalLocation location;
        uint64_t slot = range.offset + uint64_t(i) * range.descriptorSize;
        if(slot < event->second.bindings.size())
        {
          const Binding &binding = event->second.bindings[size_t(slot)];
          location.stageMask = MaskForStage(binding.access.stage);
          location.fixedBindNumber = binding.access.arrayElement;
          location.category = CategoryForDescriptorType(binding.access.type);
          location.logicalBindName = binding.name;
        }
        locations.push_back(location);
      }
    return locations;
  }

  RDResult ReadLogInitialisation(RDCFile *rdc, bool) override
  {
    @autoreleasepool
    {
      if(![[NSFileManager defaultManager] isExecutableFileAtPath:@"/usr/bin/gpudebug"])
        RETURN_ERROR_RESULT(ResultCode::APIInitFailed, "Apple Metal trace replay requires gpudebug");
      char path[] = "/tmp/renderdoc-apple-trace.XXXXXX";
      if(!mkdtemp(path))
        RETURN_ERROR_RESULT(ResultCode::FileIOFailed, "Could not create Apple Metal trace workspace");
      m_WorkDir = path;
      NSString *trace = Join(ToNS(m_WorkDir), @"capture.gputrace");
      if(![[NSFileManager defaultManager] createDirectoryAtPath:trace
                                  withIntermediateDirectories:NO
                                                   attributes:nil
                                                        error:nil])
        RETURN_ERROR_RESULT(ResultCode::FileIOFailed, "Could not create Apple Metal trace directory");
      RDResult result = MetalReadAppleTrace(rdc, ToRDC(trace));
      if(result != ResultCode::Succeeded)
        return result;

      NSArray *objects = RunDebugger(@[@"-q", @"--json", @"-t", trace, @"-c", @"go /commands"],
                                    &m_Session);
      if(!m_Session || objects.count == 0 || !BuildTree(@"/commands", m_Frame.actionList, nil) ||
         m_Frame.actionList.empty())
        RETURN_ERROR_RESULT(ResultCode::APIInitFailed, "Could not read Apple Metal trace command tree");
      return ResultCode::Succeeded;
    }
  }

  void ReplayLog(uint32_t endEventID, ReplayLogType replayType) override
  {
    m_Selected = endEventID;
    m_Before = replayType == eReplay_WithoutDraw;
  }

  void GetTextureData(ResourceId id, const Subresource &sub, const GetTextureDataParams &params,
                      bytebuf &data) override
  {
    data.clear();
    if(sub.mip || sub.slice || (sub.sample != 0 && sub.sample != ~0U) ||
       (params.remap != RemapTexture::NoRemap && params.remap != RemapTexture::RGBA8))
      return;
    const bytebuf &rgba = LoadPixels(id);
    ResourceFormat format = GetTexture(id).format;
    data = rgba;
    if(params.remap == RemapTexture::NoRemap)
    {
      if(format.BGRAOrder())
        for(size_t i = 0; i + 3 < data.size(); i += 4)
          std::swap(data[i], data[i + 2]);
      return;
    }
    if(params.typeCast != CompType::Typeless)
      format.compType = params.typeCast;
    format.SetBGRAOrder(false);
    const float range = params.whitePoint - params.blackPoint;
    const float scale = range > 0.0f ? 1.0f / range : 1.0f;
    for(size_t i = 0; i + 3 < data.size(); i += 4)
    {
      const FloatVector color = DecodeFormattedComponents(format, rgba.data() + i);
      const float channels[] = {color.x, color.y, color.z, color.w};
      for(size_t channel = 0; channel < 4; ++channel)
        data[i + channel] =
            byte(255.0f * RDCCLAMP((channels[channel] - params.blackPoint) * scale, 0.0f, 1.0f) + 0.5f);
    }
  }

  void PickPixel(ResourceId id, uint32_t x, uint32_t y, const Subresource &sub, CompType typeCast,
                 float pixel[4]) override
  {
    RDCEraseMem(pixel, 4 * sizeof(float));
    const TextureDescription desc = GetTexture(id);
    if(sub.mip || sub.slice || (sub.sample != 0 && sub.sample != ~0U) || x >= desc.width ||
       y >= desc.height)
      return;
    const bytebuf &rgba = LoadPixels(id);
    size_t offset = (size_t(y) * desc.width + x) * 4;
    if(offset + 4 <= rgba.size())
    {
      ResourceFormat format = desc.format;
      format.SetBGRAOrder(false);
      if(typeCast != CompType::Typeless)
        format.compType = typeCast;
      PixelValue value = {};
      DecodePixelData(format, rgba.data() + offset, value);
      memcpy(pixel, value.floatValue.data(), 4 * sizeof(float));
    }
  }

  void GetBufferData(ResourceId id, uint64_t offset, uint64_t length, bytebuf &data) override
  {
    data.clear();
    auto name = m_Names.find(id);
    if(name == m_Names.end() || m_Buffers.count(id) == 0)
      return;
    @autoreleasepool
    {
      NSString *path = nil;
      auto event = m_Events.find(m_Selected);
      if(event != m_Events.end())
      {
        auto input = event->second.inputs.find(id);
        if(input != event->second.inputs.end())
        {
          NSString *binding = ToNS(input->second);
          NSString *parent = binding.stringByDeletingLastPathComponent;
          path = Fetch(parent.length ? Join(ToNS(event->second.path), parent) : ToNS(event->second.path),
                       binding.lastPathComponent, @"resource.bin");
        }
      }
      else
        path = Fetch(@"/resources/buffers", ToNS(name->second), @"resource.bin");
      NSData *bytes = path ? [NSData dataWithContentsOfFile:path] : nil;
      if(offset >= bytes.length)
        return;
      uint64_t available = bytes.length - offset;
      size_t size = size_t(length ? RDCMIN(length, available) : available);
      data.assign((const byte *)bytes.bytes + offset, size);
    }
  }

protected:
  MTL::Texture *GetDisplayTexture(ResourceId textureId) override
  {
    const TextureDescription desc = GetTexture(textureId);
    const bytebuf &rgba = LoadPixels(textureId);
    if(rgba.empty())
      return nullptr;
    if(m_Display && m_DisplayID == textureId && m_DisplayEvent == m_Selected &&
       m_DisplayBefore == m_Before)
      return (MTL::Texture *)m_Display;
    @autoreleasepool
    {
      [m_Display release];
      id<MTLDevice> gpu = MTLCreateSystemDefaultDevice();
      MTLTextureDescriptor *texture =
          [MTLTextureDescriptor texture2DDescriptorWithPixelFormat:MTLPixelFormatRGBA8Unorm
                                                            width:desc.width
                                                           height:desc.height
                                                        mipmapped:NO];
      texture.storageMode = MTLStorageModeShared;
      texture.usage = MTLTextureUsageShaderRead;
      m_Display = [gpu newTextureWithDescriptor:texture];
      [gpu release];
    }
    [m_Display replaceRegion:MTLRegionMake2D(0, 0, desc.width, desc.height)
                  mipmapLevel:0
                    withBytes:rgba.data()
                  bytesPerRow:desc.width * 4];
    m_DisplayID = textureId;
    m_DisplayEvent = m_Selected;
    m_DisplayBefore = m_Before;
    return (MTL::Texture *)m_Display;
  }

private:
  struct Binding
  {
    ResourceId resource;
    DescriptorAccess access;
    rdcstr name;
  };

  struct Event
  {
    rdcstr path;
    std::map<ResourceId, rdcstr> outputs;
    std::map<ResourceId, rdcstr> inputs;
    rdcarray<Binding> bindings;
  };

  NSArray *Query(NSArray<NSString *> *commands)
  {
    NSMutableArray *arguments =
        [NSMutableArray arrayWithArray:@[@"-q", @"--json", @"-s", @(m_Session).stringValue]];
    for(NSString *command in commands)
      [arguments addObjectsFromArray:@[@"-c", command]];
    return RunDebugger(arguments);
  }

  NSArray *Children(NSString *path)
  {
    NSArray *objects = Query(@[[@"go " stringByAppendingString:path], @"list --all"]);
    return [objects.lastObject objectForKey:@"children"];
  }

  NSDictionary *Info(NSString *path, NSString *name)
  {
    NSArray *objects =
        Query(@[[@"go " stringByAppendingString:path], [@"info " stringByAppendingString:name]]);
    return objects.count == 2 ? objects.lastObject : nil;
  }

  NSString *Fetch(NSString *path, NSString *name, NSString *file)
  {
    NSString *target = Join(ToNS(m_WorkDir), file);
    [[NSFileManager defaultManager] removeItemAtPath:target error:nil];
    NSArray *objects = Query(@[[@"go " stringByAppendingString:path],
                               [NSString stringWithFormat:@"fetch %@ --out %@", name, target]]);
    if([objects.lastObject[@"path"] isEqual:target])
      return target;
    RDCWARN("Apple GPU debugger could not read %s from %s", name.UTF8String, path.UTF8String);
    return nil;
  }

  ResourceId AddResource(NSString *path, NSDictionary *row, bool output)
  {
    NSString *summary = Value(row, 1);
    if(![summary hasPrefix:@"@"])
      return ResourceId();
    NSArray<NSString *> *parts = [summary componentsSeparatedByString:@" "];
    NSString *identifier = [parts[0] substringFromIndex:1];
    if(!IsSegment(identifier))
      return ResourceId();
    rdcstr name = ToRDC(identifier);
    auto existing = m_IDs.find(name);
    if(existing != m_IDs.end())
    {
      auto texture = m_Textures.find(existing->second);
      if(output && texture != m_Textures.end())
        texture->second.creationFlags |= TextureCategory::ColorTarget;
      return existing->second;
    }

    ResourceId id = ResourceIDGen::GetNewUniqueID();
    ResourceDescription resource;
    resource.resourceId = id;
    resource.SetCustomName(ToRDC([Value(row, 0) stringByTrimmingCharactersInSet:
                                                        [NSCharacterSet characterSetWithCharactersInString:@"\""]]));

    if([identifier hasPrefix:@"tex"] && parts.count >= 3)
    {
      unsigned width = 0, height = 0;
      if(sscanf(parts[1].UTF8String, "%ux%u", &width, &height) != 2 || !width || !height)
        return ResourceId();

      NSDictionary *info = Info(path, row[@"name"]);
      if(![info[@"textureType"] isEqual:@"2D"] || [info[@"arrayLength"] intValue] != 1)
        return ResourceId();
      TextureDescription desc = {};
      desc.resourceId = id;
      desc.width = width;
      desc.height = height;
      desc.depth = desc.mips = desc.arraysize = desc.msSamp = 1;
      desc.dimension = 2;
      desc.type = TextureType::Texture2D;
      desc.creationFlags = output ? TextureCategory::ColorTarget : TextureCategory::ShaderRead;
      if([parts[2] isEqualToString:@"RGBA8Unorm"])
        desc.format = MakeResourceFormat(MTL::PixelFormatRGBA8Unorm);
      else if([parts[2] isEqualToString:@"BGRA8Unorm"])
        desc.format = MakeResourceFormat(MTL::PixelFormatBGRA8Unorm);
      else
        return ResourceId();
      desc.byteSize = uint64_t(width) * height * 4;
      m_Textures[id] = desc;
      resource.type = ResourceType::Texture;
    }
    else if([identifier hasPrefix:@"buf"])
    {
      NSDictionary *info = Info(path, row[@"name"]);
      BufferDescription desc;
      desc.resourceId = id;
      desc.length = [info[@"length"] longLongValue];
      if(!desc.length && parts.count >= 3 && [parts[2] isEqualToString:@"bytes"])
        desc.length = [parts[1] longLongValue];
      m_Buffers[id] = desc;
      resource.type = ResourceType::Buffer;
    }
    else
      return ResourceId();

    m_Resources.push_back(resource);
    m_Names[id] = name;
    m_IDs[name] = id;
    return id;
  }

  bool BuildTree(NSString *path, rdcarray<ActionDescription> &actions, NSString *pass,
                 uint32_t depth = 0)
  {
    if(depth >= 128)
      return false;
    NSArray *children = Children(path);
    if(!children)
      return false;

    for(NSDictionary *row in children)
    {
      NSString *node = row[@"name"];
      if(!IsSegment(node))
        continue;
      NSString *childPath = Join(path, node);
      const bool drawing = [node hasPrefix:@"draw"];
      const bool dispatching = [node hasPrefix:@"disp"];
      const bool blitting = [node hasPrefix:@"blit"];
      const bool renderPass = [node hasPrefix:@"re"];
      const bool encoder = renderPass || [node hasPrefix:@"ce"] || [node hasPrefix:@"be"];
      const bool commandBuffer = [node hasPrefix:@"cb"];
      const bool group = [node hasPrefix:@"grp"];
      if(!(drawing || dispatching || blitting || encoder || commandBuffer || group))
        continue;

      ActionDescription action;
      action.eventId = ++m_LastEvent;
      action.actionId = action.eventId;
      NSString *quoted = Value(row, commandBuffer ? 1 : 0);
      NSString *name = [quoted stringByTrimmingCharactersInSet:
                                 [NSCharacterSet characterSetWithCharactersInString:@"\""]];
      action.customName = ToRDC(name.length ? name : node);
      action.flags = ActionFlags::PushMarker;
      if(commandBuffer)
        action.flags |= ActionFlags::CommandBufferBoundary;
      if(encoder)
        action.flags |= ActionFlags::PassBoundary | ActionFlags::BeginPass;

      Event &event = m_Events[action.eventId];
      event.path = ToRDC(childPath);
      NSDictionary *details = nil;
      if(drawing || dispatching || blitting)
      {
        details = Info(path, node);
        if(drawing)
        {
          action.flags = ActionFlags::Drawcall;
          NSString *indexCount = details[@"indexCount"];
          action.numIndices = [(indexCount ?: details[@"vertexCount"]) intValue];
          action.numInstances = details[@"instanceCount"] ? [details[@"instanceCount"] intValue] : 1;
          action.indexOffset = [details[@"indexBufferOffset"] intValue] /
                               ([details[@"indexType"] isEqual:@"UInt32"] ? 4 : 2);
          action.vertexOffset = [details[@"vertexStart"] intValue];
          action.baseVertex = [details[@"baseVertex"] intValue];
          action.instanceOffset = [details[@"baseInstance"] intValue];
          if(indexCount)
            action.flags |= ActionFlags::Indexed;
          if(action.numInstances > 1)
            action.flags |= ActionFlags::Instanced;
        }
        if(dispatching)
          action.flags = ActionFlags::Dispatch;
        if(blitting)
          action.flags = ActionFlags::Copy;
        if(details[@"text"])
        {
          action.customName = ToRDC(details[@"text"]);
          if(name.length)
          {
            action.customName += " (";
            action.customName += ToRDC(name);
            action.customName += ")";
          }
        }

        NSArray *bindings = Children(childPath);
        for(NSDictionary *rowBinding in bindings)
        {
          NSString *slot = rowBinding[@"name"];
          if([slot hasPrefix:@"color"])
          {
            ResourceId id = AddResource(childPath, rowBinding, true);
            NSUInteger index = [[slot substringFromIndex:5] integerValue];
            if(id != ResourceId() && index < action.outputs.size())
            {
              action.outputs[index] = id;
              event.outputs[id] = ToRDC(slot);
              m_Usage[id].push_back(EventUsage(action.eventId, ResourceUsage::ColorTarget));
            }
          }
          if([slot isEqual:@"indexBuffer"])
          {
            ResourceId id = AddResource(childPath, rowBinding, false);
            if(id != ResourceId())
            {
              event.inputs[id] = ToRDC(slot);
              m_Usage[id].push_back(EventUsage(action.eventId, ResourceUsage::IndexBuffer));
            }
          }
          if([slot isEqual:@"fragment"] || [slot isEqual:@"vertex"] || [slot isEqual:@"compute"])
          {
            NSString *stage = Join(childPath, slot);
            for(NSDictionary *bound in Children(stage))
            {
              NSString *bindingName = bound[@"name"];
              if(![bindingName hasPrefix:@"tex["] && ![bindingName hasPrefix:@"buf["])
                continue;
              ResourceId id = AddResource(stage, bound, false);
              if(id == ResourceId())
                continue;
              event.inputs[id] = ToRDC(Join(slot, bindingName));
              if(![bindingName hasPrefix:@"tex["])
                continue;
              Binding binding;
              binding.resource = id;
              binding.name = ToRDC(bindingName);
              binding.access.stage = [slot isEqual:@"fragment"] ? ShaderStage::Pixel :
                                     [slot isEqual:@"vertex"] ? ShaderStage::Vertex :
                                                                ShaderStage::Compute;
              binding.access.type = DescriptorType::Image;
              binding.access.index = DescriptorAccess::NoShaderBinding;
              binding.access.arrayElement = uint32_t([[bindingName substringFromIndex:4] intValue]);
              binding.access.descriptorStore = m_DescriptorStore;
              binding.access.byteOffset = uint32_t(event.bindings.size());
              binding.access.byteSize = 1;
              event.bindings.push_back(std::move(binding));
            }
          }
        }
      }

      APIEvent apiEvent;
      apiEvent.eventId = action.eventId;
      apiEvent.chunkIndex = uint32_t(m_Structured->chunks.size());
      SDChunk *chunk = new SDChunk(action.customName);
      if(details)
      {
        for(NSString *key in details)
        {
          id value = details[key];
          if([value isKindOfClass:[NSString class]])
            chunk->AddAndOwnChild(makeSDString(ToRDC(key), ToRDC(value)));
        }
      }
      m_Structured->chunks.push_back(chunk);
      action.events.push_back(apiEvent);
      if(!(drawing || dispatching || blitting) &&
         !BuildTree(childPath, action.children, renderPass ? childPath : pass, depth + 1))
        return false;
      if(pass && !event.outputs.empty())
        m_RenderPasses[action.eventId] = ToRDC(pass);
      actions.push_back(std::move(action));
    }
    return true;
  }

  const bytebuf &LoadPixels(ResourceId id)
  {
    if(id == m_CachedID && m_CachedEvent == m_Selected && m_CachedBefore == m_Before)
      return m_Pixels;
    m_Pixels.clear();
    m_CachedID = id;
    m_CachedEvent = m_Selected;
    m_CachedBefore = m_Before;
    const auto tex = m_Textures.find(id);
    if(tex == m_Textures.end())
      return m_Pixels;
    @autoreleasepool
    {
      NSString *path = nil;
      auto event = m_Events.find(m_Selected);
      if(event != m_Events.end())
      {
        auto output = event->second.outputs.find(id);
        auto input = event->second.inputs.find(id);
        if(output != event->second.outputs.end())
        {
          if(!m_Before)
            path = Fetch(ToNS(event->second.path), ToNS(output->second), @"texture.png");
          else
          {
            // gpudebug exposes post-draw images. A preceding draw in the same render pass
            // provides the actual existing attachment; a load clear by itself does not.
            auto pass = m_RenderPasses.find(m_Selected);
            while(pass != m_RenderPasses.end() && event != m_Events.begin())
            {
              --event;
              auto priorPass = m_RenderPasses.find(event->first);
              auto priorOutput = event->second.outputs.find(id);
              if(priorPass == m_RenderPasses.end())
                continue;
              if(priorPass->second == pass->second && priorOutput != event->second.outputs.end())
                path = Fetch(ToNS(event->second.path), ToNS(priorOutput->second), @"texture.png");
              break;
            }
          }
        }
        else if(input != event->second.inputs.end())
        {
          NSString *binding = ToNS(input->second);
          path = Fetch(Join(ToNS(event->second.path), binding.stringByDeletingLastPathComponent),
                       binding.lastPathComponent, @"texture.png");
        }
      }
      if(!path)
        return m_Pixels;
      int width = 0, height = 0, components = 0;
      stbi_uc *bytes = stbi_load(path.fileSystemRepresentation, &width, &height, &components, 4);
      if(bytes && uint32_t(width) == tex->second.width && uint32_t(height) == tex->second.height)
        m_Pixels.assign(bytes, size_t(width) * height * 4);
      stbi_image_free(bytes);
    }
    return m_Pixels;
  }

  FrameRecord m_Frame;
  SDFile *m_Structured = new SDFile();
  rdcarray<const ShaderReflection *> m_Shaders;
  rdcarray<ResourceDescription> m_Resources;
  std::map<rdcstr, ResourceId> m_IDs;
  std::map<ResourceId, rdcstr> m_Names;
  std::map<ResourceId, TextureDescription> m_Textures;
  std::map<ResourceId, BufferDescription> m_Buffers;
  std::map<ResourceId, rdcarray<EventUsage>> m_Usage;
  std::map<uint32_t, Event> m_Events;
  std::map<uint32_t, rdcstr> m_RenderPasses;
  rdcstr m_WorkDir;
  NSUInteger m_Session = 0;
  ResourceId m_DescriptorStore = ResourceIDGen::GetNewUniqueID();
  uint32_t m_BindingEvent = 0;
  uint32_t m_LastEvent = 0;
  uint32_t m_Selected = 0;
  bool m_Before = false;
  ResourceId m_CachedID;
  uint32_t m_CachedEvent = ~0U;
  bool m_CachedBefore = false;
  bytebuf m_Pixels;
  id<MTLTexture> m_Display = nil;
  ResourceId m_DisplayID;
  uint32_t m_DisplayEvent = 0;
  bool m_DisplayBefore = false;
};
}

IReplayDriver *CreateAppleTraceReplay()
{
  return new AppleTraceReplay();
}
