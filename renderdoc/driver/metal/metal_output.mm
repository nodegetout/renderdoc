#import <Metal/Metal.h>
#import <QuartzCore/CAMetalLayer.h>
// The public replay header aliases native window handles to opaque pointers for its C++ API.
#define NSView RenderDocViewHandle
#define CALayer RenderDocLayerHandle
#include "metal_output.h"
#undef CALayer
#undef NSView

struct MetalOutputDriver::Outputs
{
  struct Window
  {
    CAMetalLayer *layer = nil;
    id<MTLTexture> image = nil;
    int32_t width = 0, height = 0;
    FloatVector dark, light;
  };

  std::map<uint64_t, Window> windows;
  uint64_t nextId = 1, bound = 0;
  id<MTLDevice> device = nil;
  id<MTLCommandQueue> queue = nil;
  id<MTLRenderPipelineState> pipeline = nil;

  bool Prepare(id<MTLDevice> gpu)
  {
    if(pipeline)
      return gpu == device;
    if(!device)
    {
      device = [gpu retain];
      queue = [device newCommandQueue];
    }

    static const char *source = R"metal(
#include <metal_stdlib>
using namespace metal;
vertex float4 vs(uint i [[vertex_id]]) {
  const float2 positions[] = { float2(-1,-1), float2(3,-1), float2(-1,3) };
  return float4(positions[i], 0, 1);
}
struct Params { float4 view, range, mask, dark, light; };
fragment float4 fs(float4 pos [[position]], texture2d<float> tex [[texture(0)]],
                   constant Params &p [[buffer(0)]]) {
  float4 bg = (uint(pos.x/16) + uint(pos.y/16)) % 2 ? p.light : p.dark;
  float2 xy = (pos.xy - p.view.xy) / p.view.z;
  if(any(xy < 0) || xy.x >= tex.get_width() || xy.y >= tex.get_height()) return bg;
  uint2 uv = uint2(xy);
  if(p.view.w != 0) uv.y = tex.get_height() - 1 - uv.y;
  float4 c = clamp((tex.read(uv) - p.range.x) * p.range.y, 0.f, 1.f);
  if(p.range.z != 0) c.rgb = select(1.055f*pow(c.rgb,float3(1.f/2.4f))-0.055f,
                                    12.92f*c.rgb, c.rgb <= 0.0031308f);
  if(dot(p.mask,float4(1)) == 1) return float4(float3(dot(c,p.mask)), 1);
  return float4(mix(bg.rgb,c.rgb*p.mask.rgb,p.mask.a == 0 ? 1.f : c.a),1);
})metal";
    NSError *error = nil;
    id<MTLLibrary> library = [device newLibraryWithSource:[NSString stringWithUTF8String:source]
                                                  options:nil
                                                    error:&error];
    if(library)
    {
      MTLRenderPipelineDescriptor *desc = [[MTLRenderPipelineDescriptor alloc] init];
      id<MTLFunction> vs = [library newFunctionWithName:@"vs"];
      id<MTLFunction> fs = [library newFunctionWithName:@"fs"];
      desc.vertexFunction = vs;
      desc.fragmentFunction = fs;
      desc.colorAttachments[0].pixelFormat = MTLPixelFormatBGRA8Unorm;
      pipeline = [device newRenderPipelineStateWithDescriptor:desc error:&error];
      [fs release];
      [vs release];
      [desc release];
      [library release];
    }
    if(!pipeline)
      RDCERR("Metal texture viewer pipeline: %s", error.localizedDescription.UTF8String);
    return pipeline != nil;
  }

  bool Allocate(Window &w)
  {
    if(w.image)
      return true;
    if(!device || w.width <= 0 || w.height <= 0)
      return false;
    MTLTextureDescriptor *desc =
        [MTLTextureDescriptor texture2DDescriptorWithPixelFormat:MTLPixelFormatBGRA8Unorm
                                                           width:(NSUInteger)w.width
                                                          height:(NSUInteger)w.height
                                                       mipmapped:NO];
    desc.usage = MTLTextureUsageRenderTarget;
    desc.storageMode = MTLStorageModeShared;
    w.image = [device newTextureWithDescriptor:desc];
    return w.image != nil;
  }
};

MetalOutputDriver::MetalOutputDriver() : m_Outputs(new Outputs)
{
}

MetalOutputDriver::~MetalOutputDriver()
{
  while(!m_Outputs->windows.empty())
    DestroyOutputWindow(m_Outputs->windows.begin()->first);
  [m_Outputs->pipeline release];
  [m_Outputs->queue release];
  [m_Outputs->device release];
  delete m_Outputs;
}

uint64_t MetalOutputDriver::MakeOutputWindow(WindowingData window, bool depth)
{
  Outputs::Window w;
  if(window.system == WindowingSystem::MacOS && window.macOS.layer)
    w.layer = [(CAMetalLayer *)window.macOS.layer retain];
  else if(window.system == WindowingSystem::Headless)
  {
    w.width = window.headless.width;
    w.height = window.headless.height;
  }
  else
    return 0;
  uint64_t windowId = m_Outputs->nextId++;
  m_Outputs->windows[windowId] = w;
  CheckResizeOutputWindow(windowId);
  return windowId;
}

void MetalOutputDriver::DestroyOutputWindow(uint64_t windowId)
{
  auto it = m_Outputs->windows.find(windowId);
  if(it == m_Outputs->windows.end())
    return;
  [it->second.image release];
  [it->second.layer release];
  m_Outputs->windows.erase(it);
}

bool MetalOutputDriver::CheckResizeOutputWindow(uint64_t windowId)
{
  auto it = m_Outputs->windows.find(windowId);
  if(it == m_Outputs->windows.end() || !it->second.layer)
    return false;
  Outputs::Window &w = it->second;
  CGSize size = w.layer.drawableSize;
  if(w.width == (int32_t)size.width && w.height == (int32_t)size.height)
    return false;
  w.width = (int32_t)size.width;
  w.height = (int32_t)size.height;
  [w.image release];
  w.image = nil;
  return true;
}

void MetalOutputDriver::GetOutputWindowDimensions(uint64_t windowId, int32_t &w, int32_t &h)
{
  auto it = m_Outputs->windows.find(windowId);
  w = it == m_Outputs->windows.end() ? 0 : it->second.width;
  h = it == m_Outputs->windows.end() ? 0 : it->second.height;
}

void MetalOutputDriver::BindOutputWindow(uint64_t windowId, bool)
{
  m_Outputs->bound = windowId;
}

void MetalOutputDriver::ClearOutputWindowColor(uint64_t windowId, FloatVector col)
{
  auto it = m_Outputs->windows.find(windowId);
  if(it == m_Outputs->windows.end())
    return;
  Outputs::Window &w = it->second;
  w.light = w.dark = col;
  if(!m_Outputs->Allocate(w))
    return;
  @autoreleasepool
  {
    MTLRenderPassDescriptor *pass = [MTLRenderPassDescriptor renderPassDescriptor];
    pass.colorAttachments[0].texture = w.image;
    pass.colorAttachments[0].loadAction = MTLLoadActionClear;
    pass.colorAttachments[0].storeAction = MTLStoreActionStore;
    pass.colorAttachments[0].clearColor = MTLClearColorMake(col.x, col.y, col.z, col.w);
    id<MTLCommandBuffer> cmd = [m_Outputs->queue commandBuffer];
    [[cmd renderCommandEncoderWithDescriptor:pass] endEncoding];
    [cmd commit];
  }
}

void MetalOutputDriver::RenderCheckerboard(FloatVector dark, FloatVector light)
{
  auto it = m_Outputs->windows.find(m_Outputs->bound);
  if(it != m_Outputs->windows.end())
  {
    it->second.dark = dark;
    it->second.light = light;
  }
}

bool MetalOutputDriver::RenderTexture(TextureDisplay cfg)
{
  auto it = m_Outputs->windows.find(m_Outputs->bound);
  if(it == m_Outputs->windows.end())
    return false;
  @autoreleasepool
  {
    id<MTLTexture> tex = (id<MTLTexture>)GetDisplayTexture(cfg.resourceId);
    if(!tex || tex.textureType != MTLTextureType2D || cfg.subresource.mip || cfg.subresource.slice)
      return false;
    Outputs::Window &w = it->second;
    if(!m_Outputs->Prepare(tex.device) || !m_Outputs->Allocate(w))
      return false;
    float scale = cfg.scale, x = cfg.xOffset, y = cfg.yOffset;
    if(scale <= 0.f)
    {
      scale = RDCMIN((float)w.width / (float)tex.width, (float)w.height / (float)tex.height);
      x = ((float)w.width - scale * (float)tex.width) * 0.5f;
      y = ((float)w.height - scale * (float)tex.height) * 0.5f;
    }
    FloatVector params[] = {
        FloatVector(x, y, scale, cfg.flipY ? 1.f : 0.f),
        FloatVector(cfg.rangeMin, 1.f / RDCMAX(0.00001f, cfg.rangeMax - cfg.rangeMin),
                    cfg.linearDisplayAsGamma ? 1.f : 0.f, 0.f),
        FloatVector(cfg.red, cfg.green, cfg.blue, cfg.alpha),
        w.dark,
        w.light,
    };
    MTLRenderPassDescriptor *pass = [MTLRenderPassDescriptor renderPassDescriptor];
    pass.colorAttachments[0].texture = w.image;
    pass.colorAttachments[0].loadAction = MTLLoadActionDontCare;
    pass.colorAttachments[0].storeAction = MTLStoreActionStore;
    id<MTLCommandBuffer> cmd = [m_Outputs->queue commandBuffer];
    id<MTLRenderCommandEncoder> enc = [cmd renderCommandEncoderWithDescriptor:pass];
    [enc setRenderPipelineState:m_Outputs->pipeline];
    [enc setFragmentTexture:tex atIndex:0];
    [enc setFragmentBytes:params length:sizeof(params) atIndex:0];
    [enc drawPrimitives:MTLPrimitiveTypeTriangle vertexStart:0 vertexCount:3];
    [enc endEncoding];
    [cmd commit];
    [cmd waitUntilCompleted];
    return cmd.status == MTLCommandBufferStatusCompleted;
  }
}

void MetalOutputDriver::FlipOutputWindow(uint64_t windowId)
{
  auto it = m_Outputs->windows.find(windowId);
  if(it == m_Outputs->windows.end() || !it->second.layer || !it->second.image)
    return;
  @autoreleasepool
  {
    Outputs::Window &w = it->second;
    if(w.layer.device != m_Outputs->device)
      w.layer.device = m_Outputs->device;
    w.layer.framebufferOnly = NO;
    id<CAMetalDrawable> drawable = [w.layer nextDrawable];
    if(!drawable || drawable.texture.width != w.image.width ||
       drawable.texture.height != w.image.height)
      return;
    id<MTLCommandBuffer> cmd = [m_Outputs->queue commandBuffer];
    id<MTLBlitCommandEncoder> enc = [cmd blitCommandEncoder];
    [enc copyFromTexture:w.image toTexture:drawable.texture];
    [enc endEncoding];
    [cmd presentDrawable:drawable];
    [cmd commit];
  }
}

void MetalOutputDriver::GetOutputWindowData(uint64_t windowId, bytebuf &ret)
{
  auto it = m_Outputs->windows.find(windowId);
  if(it == m_Outputs->windows.end() || !it->second.image)
    return;
  @autoreleasepool
  {
    Outputs::Window &w = it->second;
    id<MTLCommandBuffer> fence = [m_Outputs->queue commandBuffer];
    [fence commit];
    [fence waitUntilCompleted];
    bytebuf bgra;
    bgra.resize(size_t(w.width) * size_t(w.height) * 4);
    [w.image getBytes:bgra.data()
          bytesPerRow:size_t(w.width) * 4
           fromRegion:MTLRegionMake2D(0, 0, (NSUInteger)w.width, (NSUInteger)w.height)
          mipmapLevel:0];
    ret.resize(size_t(w.width) * size_t(w.height) * 3);
    for(size_t i = 0; i < ret.size() / 3; i++)
    {
      ret[3 * i] = bgra[4 * i + 2];
      ret[3 * i + 1] = bgra[4 * i + 1];
      ret[3 * i + 2] = bgra[4 * i];
    }
  }
}
