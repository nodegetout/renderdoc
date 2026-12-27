#import <Foundation/Foundation.h>
#import <Metal/Metal.h>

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
      return Fail("Usage: metal_compute <capture path template>");

    void *api = nullptr;
    if(!RENDERDOC_GetAPI(eRENDERDOC_API_Version_1_0_0, &api))
      return Fail("Could not obtain the RenderDoc API");

    auto *rdoc = static_cast<RENDERDOC_API_1_0_0 *>(api);
    rdoc->SetCaptureFilePathTemplate(argv[1]);

    id<MTLDevice> device = MTLCreateSystemDefaultDevice();
    if(!device)
      return Fail("Could not create the Metal device");

    NSString *source = @(R"(
#include <metal_stdlib>
using namespace metal;

kernel void writePattern(texture2d<float, access::write> output [[texture(0)]],
                         uint2 pixel [[thread_position_in_grid]])
{
  const float4 color = float4(pixel.x * 8u, pixel.y * 8u, (pixel.x ^ pixel.y) * 8u, 255.0);
  output.write(color / 255.0, pixel);
}
)");
    NSError *error = nil;
    id<MTLLibrary> library = [device newLibraryWithSource:source options:nil error:&error];
    if(!library)
      return Fail("Could not compile the compute shaders", error);

    id<MTLFunction> function = [library newFunctionWithName:@"writePattern"];
    if(!function)
      return Fail("Could not load the compute function");

    id<MTLComputePipelineState> pipeline =
        [device newComputePipelineStateWithFunction:function error:&error];
    if(!pipeline)
      return Fail("Could not create the compute pipeline", error);

    constexpr NSUInteger size = 32;
    MTLTextureDescriptor *textureDescriptor =
        [MTLTextureDescriptor texture2DDescriptorWithPixelFormat:MTLPixelFormatRGBA8Unorm
                                                           width:size
                                                          height:size
                                                       mipmapped:NO];
    textureDescriptor.storageMode = MTLStorageModePrivate;
    textureDescriptor.usage = MTLTextureUsageShaderRead | MTLTextureUsageShaderWrite |
                              MTLTextureUsageRenderTarget;
    id<MTLTexture> output = [device newTextureWithDescriptor:textureDescriptor];
    if(!output)
      return Fail("Could not allocate the compute output texture");
    output.label = @"Compute Output";

    id<MTLCommandQueue> queue = [device newCommandQueue];
    if(!queue)
      return Fail("Could not create the Metal command queue");

    auto *captureDevice = (__bridge void *)device;
    rdoc->StartFrameCapture(captureDevice, nullptr);
    if(!rdoc->IsFrameCapturing())
      return Fail("Could not start the RenderDoc capture");

    id<MTLCommandBuffer> commandBuffer = [queue commandBuffer];
    if(!commandBuffer)
      return Fail("Could not create the Metal command buffer");

    MTLRenderPassDescriptor *pass = [MTLRenderPassDescriptor renderPassDescriptor];
    pass.colorAttachments[0].texture = output;
    pass.colorAttachments[0].loadAction = MTLLoadActionClear;
    pass.colorAttachments[0].clearColor = MTLClearColorMake(0.0, 0.0, 1.0, 1.0);
    pass.colorAttachments[0].storeAction = MTLStoreActionStore;
    id<MTLRenderCommandEncoder> clear = [commandBuffer renderCommandEncoderWithDescriptor:pass];
    if(!clear)
      return Fail("Could not create the clear encoder");
    [clear endEncoding];

    id<MTLComputeCommandEncoder> compute = [commandBuffer computeCommandEncoder];
    if(!compute)
      return Fail("Could not create the compute encoder");

    const MTLSize threads = MTLSizeMake(8, 8, 1);
    [compute setComputePipelineState:pipeline];
    [compute setTexture:output atIndex:0];
    [compute dispatchThreadgroups:MTLSizeMake(4, 2, 1) threadsPerThreadgroup:threads];
    [compute dispatchThreadgroups:MTLSizeMake(4, 4, 1) threadsPerThreadgroup:threads];
    [compute endEncoding];
    [commandBuffer commit];
    [commandBuffer waitUntilCompleted];
    if(commandBuffer.status != MTLCommandBufferStatusCompleted)
      return Fail("Metal did not complete the compute dispatches", commandBuffer.error);

    if(!rdoc->EndFrameCapture(captureDevice, nullptr) || rdoc->GetNumCaptures() != 1)
      return Fail("RenderDoc did not save one Metal capture");

    uint32_t pathLength = 0;
    if(!rdoc->GetCapture(0, nullptr, &pathLength, nullptr) || pathLength == 0)
      return Fail("Could not obtain the capture path length");
    std::vector<char> capturePath(pathLength);
    if(!rdoc->GetCapture(0, capturePath.data(), &pathLength, nullptr))
      return Fail("Could not obtain the capture path");

    puts(capturePath.data());
    return 0;
  }
}
