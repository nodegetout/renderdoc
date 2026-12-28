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

#include "api/replay/apidefs.h"
#include "core/core.h"
#include "serialise/rdcfile.h"
#include "metal_apple_trace.h"

#include <map>
#include <memory>
#include <mutex>

namespace
{
class MetalQueueCapturer final : public IFrameCapturer
{
public:
  MetalQueueCapturer(id<MTLDevice> device, id<MTLCommandQueue> queue)
      : m_Device([device retain]), m_Queue([queue retain])
  {
  }

  ~MetalQueueCapturer()
  {
    [m_Queue release];
    [m_Device release];
  }

  RDCDriver GetFrameCaptureDriver() override { return RDCDriver::Metal; }
  id<MTLCommandQueue> Queue() const { return m_Queue; }
  bool IsCapturing() const { return m_TemporaryDirectory != nil; }
  bool HasActiveFrameCapture(DeviceOwnedWindow devWnd) override
  {
    return MatchesDevice(devWnd) && IsCapturing();
  }

  bool Tick()
  {
    RenderDoc &renderdoc = RenderDoc::Inst();
    DeviceOwnedWindow devWnd(m_Device, nullptr);
    ++m_CompletedFrames;
    renderdoc.AddActiveDriver(RDCDriver::Metal, true);
    renderdoc.Tick();

    bool saved = true;
    if(IsCapturing() && m_CaptureFrame != ~0U)
      saved = renderdoc.EndFrameCapture(devWnd);

    const uint32_t nextFrame = m_CompletedFrames + 1;
    if(!IsCapturing() && renderdoc.ShouldTriggerCapture(nextFrame))
    {
      renderdoc.StartFrameCapture(devWnd);
      if(!IsCapturing())
        return false;
      m_CaptureFrame = nextFrame;
    }
    return saved;
  }

  void StartFrameCapture(DeviceOwnedWindow devWnd) override { TryStartFrameCapture(devWnd); }

  bool TryStartFrameCapture(DeviceOwnedWindow devWnd) override
  {
    if(!MatchesDevice(devWnd) || IsCapturing())
      return false;

    @autoreleasepool
    {
      MTLCaptureManager *manager = [MTLCaptureManager sharedCaptureManager];
      if([manager isCapturing] || ![manager supportsDestination:MTLCaptureDestinationGPUTraceDocument])
      {
        RDCERR("Metal queue capture requires an available GPU trace document destination");
        return false;
      }

      NSString *temporaryPath =
          [NSTemporaryDirectory() stringByAppendingPathComponent:@"renderdoc-metal.XXXXXX"];
      rdcstr directory([temporaryPath fileSystemRepresentation]);
      if(!mkdtemp(&directory[0]))
      {
        RDCERR("Couldn't create the Metal queue capture temporary directory");
        return false;
      }

      NSString *captureDirectory =
          [[NSFileManager defaultManager] stringWithFileSystemRepresentation:directory.c_str()
                                                                     length:directory.size()];
      NSString *tracePath = [captureDirectory stringByAppendingPathComponent:@"frame.gputrace"];

      MTLCaptureDescriptor *descriptor = [[MTLCaptureDescriptor alloc] init];
      descriptor.captureObject = m_Queue;
      descriptor.destination = MTLCaptureDestinationGPUTraceDocument;
      descriptor.outputURL = [NSURL fileURLWithPath:tracePath isDirectory:YES];

      NSError *error = nil;
      bool started = [manager startCaptureWithDescriptor:descriptor error:&error];
      [descriptor release];
      if(!started)
      {
        RDCERR("Couldn't start Metal queue capture: %s", [[error localizedDescription] UTF8String]);
        [[NSFileManager defaultManager] removeItemAtPath:captureDirectory error:nullptr];
        return false;
      }

      m_TemporaryDirectory = [captureDirectory retain];
      return true;
    }
  }

  bool EndFrameCapture(DeviceOwnedWindow devWnd) override
  {
    if(!HasActiveFrameCapture(devWnd))
      return false;

    @autoreleasepool
    {
      [[MTLCaptureManager sharedCaptureManager] stopCapture];
      const uint32_t frameNumber = m_CaptureFrame;
      RenderDoc &renderdoc = RenderDoc::Inst();
      RDCFile *rdc = renderdoc.CreateRDC(RDCDriver::Metal, frameNumber, {});
      bool saved = false;

      if(rdc)
      {
        NSString *tracePath = [m_TemporaryDirectory stringByAppendingPathComponent:@"frame.gputrace"];
        RDResult result = MetalWriteAppleTrace(rdc, [tracePath fileSystemRepresentation]);
        if(result == ResultCode::Succeeded)
        {
          saved = true;
        }
        else
        {
          RDCERR("Couldn't write the Metal queue capture: %s", result.message.c_str());
          rdcstr filename = rdc->GetFilename();
          SAFE_DELETE(rdc);
          FileIO::Delete(filename);
        }
      }

      renderdoc.FinishCaptureWriting(rdc, frameNumber);
      RemoveTemporaryDirectory();
      return saved;
    }
  }

  bool DiscardFrameCapture(DeviceOwnedWindow devWnd) override
  {
    if(!HasActiveFrameCapture(devWnd))
      return false;

    @autoreleasepool
    {
      [[MTLCaptureManager sharedCaptureManager] stopCapture];
      RemoveTemporaryDirectory();
    }
    return true;
  }

  uint32_t SetObjectAnnotation(void *, const char *, RENDERDOC_AnnotationType, uint32_t,
                               const RENDERDOC_AnnotationValue *) override
  {
    return 2;
  }

  uint32_t SetCommandAnnotation(void *, const char *, RENDERDOC_AnnotationType, uint32_t,
                                const RENDERDOC_AnnotationValue *) override
  {
    return 2;
  }

private:
  bool MatchesDevice(DeviceOwnedWindow devWnd) const
  {
    return (!devWnd.device || devWnd.device == m_Device) && !devWnd.windowHandle;
  }

  void RemoveTemporaryDirectory()
  {
    NSError *error = nil;
    if(![[NSFileManager defaultManager] removeItemAtPath:m_TemporaryDirectory error:&error])
      RDCWARN("Couldn't remove temporary Metal queue capture: %s",
              [[error localizedDescription] UTF8String]);

    [m_TemporaryDirectory release];
    m_TemporaryDirectory = nil;
    m_CaptureFrame = ~0U;
  }

  id<MTLDevice> m_Device;
  id<MTLCommandQueue> m_Queue;
  NSString *m_TemporaryDirectory = nil;
  uint32_t m_CompletedFrames = 0;
  uint32_t m_CaptureFrame = ~0U;
};

std::mutex metalQueueCapturersLock;
std::map<void *, std::unique_ptr<MetalQueueCapturer>> metalQueueCapturers;
}

extern "C" RENDERDOC_API int RENDERDOC_CC RENDERDOC_RegisterMetalCaptureQueue(void *device,
                                                                            void *queue)
{
  if(!device || !queue || RenderDoc::Inst().IsReplayApp())
    return 0;

  @autoreleasepool
  {
    id<MTLDevice> metalDevice = (id<MTLDevice>)device;
    id<MTLCommandQueue> metalQueue = (id<MTLCommandQueue>)queue;
    if([metalQueue device] != metalDevice)
      return 0;

    std::lock_guard<std::mutex> guard(metalQueueCapturersLock);
    auto registered = metalQueueCapturers.find(device);
    if(registered != metalQueueCapturers.end())
      return registered->second->Queue() == metalQueue ? 1 : 0;

    auto capturer = std::make_unique<MetalQueueCapturer>(metalDevice, metalQueue);
    if(!RenderDoc::Inst().AddDeviceFrameCapturer(device, capturer.get(), false))
      return 0;
    metalQueueCapturers.emplace(device, std::move(capturer));
    return 1;
  }
}

extern "C" RENDERDOC_API int RENDERDOC_CC RENDERDOC_UnregisterMetalCaptureQueue(void *device,
                                                                              void *queue)
{
  std::lock_guard<std::mutex> guard(metalQueueCapturersLock);
  auto registered = metalQueueCapturers.find(device);
  if(registered == metalQueueCapturers.end() ||
     registered->second->Queue() != (id<MTLCommandQueue>)queue || registered->second->IsCapturing())
    return 0;

  RenderDoc::Inst().RemoveDeviceFrameCapturer(device, registered->second.get());
  metalQueueCapturers.erase(registered);
  return 1;
}

extern "C" RENDERDOC_API int RENDERDOC_CC RENDERDOC_TickMetalCaptureQueue(void *device, void *queue)
{
  std::lock_guard<std::mutex> guard(metalQueueCapturersLock);
  auto registered = metalQueueCapturers.find(device);
  if(registered == metalQueueCapturers.end() || registered->second->Queue() != queue)
    return 0;

  return registered->second->Tick() ? 1 : 0;
}
