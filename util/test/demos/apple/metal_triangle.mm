#import <Cocoa/Cocoa.h>
#import <Metal/Metal.h>
#import <QuartzCore/CAMetalLayer.h>

#include <stdio.h>
#include <vector>
#include "renderdoc_app.h"

extern "C" int RENDERDOC_CC RENDERDOC_GetAPI(RENDERDOC_Version version, void **api);

static int Fail(const char *message, NSError *error = nil)
{
  fprintf(stderr, "%s%s%s\n", message, error ? ": " : "",
          error ? error.localizedDescription.UTF8String : "");
  return 1;
}

int main(int argc, char **argv)
{
  @autoreleasepool
  {
    if(argc != 2)
      return Fail("Usage: metal_triangle <capture path template>");

    void *api = nullptr;
    if(!RENDERDOC_GetAPI(eRENDERDOC_API_Version_1_0_0, &api))
      return Fail("Could not obtain the RenderDoc API");

    auto *rdoc = static_cast<RENDERDOC_API_1_0_0 *>(api);
    rdoc->SetCaptureFilePathTemplate(argv[1]);

    [NSApplication sharedApplication];
    rdoc->TriggerCapture();
    id<MTLDevice> device = MTLCreateSystemDefaultDevice();
    if(!device)
      return Fail("Could not create the Metal device");

    constexpr NSUInteger size = 64;
    NSRect frame = NSMakeRect(0, 0, size, size);
    NSWindow *window = [[NSWindow alloc] initWithContentRect:frame
                                                   styleMask:NSWindowStyleMaskTitled
                                                     backing:NSBackingStoreBuffered
                                                       defer:NO];
    window.title = @"RenderDoc Metal triangle";

    CAMetalLayer *layer = [CAMetalLayer layer];
    layer.device = device;
    layer.pixelFormat = MTLPixelFormatBGRA8Unorm;
    layer.drawableSize = CGSizeMake(size, size);
    window.contentView.layer = layer;
    [window makeKeyAndOrderFront:nil];

    NSString *source = @(R"(
#include <metal_stdlib>
using namespace metal;

vertex float4 triangleVS(uint id [[vertex_id]])
{
  const float2 positions[] = {float2(-0.75, -0.75), float2(0.75, -0.75), float2(0.0, 0.75)};
  return float4(positions[id], 0.0, 1.0);
}

fragment float4 trianglePS()
{
  return float4(0.0, 1.0, 0.0, 1.0);
}
)");
    NSError *error = nil;
    id<MTLLibrary> library = [device newLibraryWithSource:source options:nil error:&error];
    if(!library)
      return Fail("Could not compile the triangle shader", error);

    MTLRenderPipelineDescriptor *pipelineDescriptor = [[MTLRenderPipelineDescriptor alloc] init];
    pipelineDescriptor.vertexFunction = [library newFunctionWithName:@"triangleVS"];
    pipelineDescriptor.fragmentFunction = [library newFunctionWithName:@"trianglePS"];
    pipelineDescriptor.colorAttachments[0].pixelFormat = layer.pixelFormat;
    id<MTLRenderPipelineState> pipeline =
        [device newRenderPipelineStateWithDescriptor:pipelineDescriptor error:&error];
    if(!pipeline)
      return Fail("Could not create the triangle pipeline", error);

    id<CAMetalDrawable> drawable = [layer nextDrawable];
    if(!drawable)
      return Fail("Could not acquire a Metal drawable");

    id<MTLCommandQueue> queue = [device newCommandQueue];
    id<MTLCommandBuffer> commandBuffer = [queue commandBuffer];
    MTLRenderPassDescriptor *pass = [MTLRenderPassDescriptor renderPassDescriptor];
    pass.colorAttachments[0].texture = drawable.texture;
    pass.colorAttachments[0].loadAction = MTLLoadActionClear;
    pass.colorAttachments[0].clearColor = MTLClearColorMake(0.0, 0.0, 1.0, 1.0);
    pass.colorAttachments[0].storeAction = MTLStoreActionStore;

    id<MTLRenderCommandEncoder> encoder = [commandBuffer renderCommandEncoderWithDescriptor:pass];
    if(!encoder)
      return Fail("Could not create the triangle render encoder");

    [encoder setRenderPipelineState:pipeline];
    [encoder drawPrimitives:MTLPrimitiveTypeTriangle vertexStart:0 vertexCount:3];
    [encoder endEncoding];
    [commandBuffer presentDrawable:drawable];
    [commandBuffer commit];
    [commandBuffer waitUntilCompleted];
    if(commandBuffer.status != MTLCommandBufferStatusCompleted)
      return Fail("Metal did not complete the triangle render", commandBuffer.error);

    uint32_t captureCount = rdoc->GetNumCaptures();
    if(captureCount != 1)
      return Fail("RenderDoc did not save one Metal capture");

    uint32_t pathLength = 0;
    rdoc->GetCapture(0, nullptr, &pathLength, nullptr);
    std::vector<char> capturePath(pathLength);
    if(!rdoc->GetCapture(0, capturePath.data(), &pathLength, nullptr))
      return Fail("Could not obtain the capture path");

    puts(capturePath.data());
    return 0;
  }
}
