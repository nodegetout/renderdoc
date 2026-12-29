#import <Cocoa/Cocoa.h>
#include <QuartzCore/CAMetalLayer.h>

extern "C" void resizeNSViewMetalLayer(void *handle, int width, int height)
{
  NSView *view = (NSView *)handle;
  if([view.layer isKindOfClass:[CAMetalLayer class]])
  {
    CAMetalLayer *layer = (CAMetalLayer *)view.layer;
    CGSize size = CGSizeMake(width, height);
    if(!CGSizeEqualToSize(layer.drawableSize, size))
      layer.drawableSize = size;
  }
}

// taken from Arseny's comment explaining how to make Qt widgets metal compatible:
// https://github.com/KhronosGroup/MoltenVK/issues/78#issuecomment-369838674
extern "C" void *makeNSViewMetalCompatible(void *handle)
{
  NSView *view = (NSView *)handle;
  assert([view isKindOfClass:[NSView class]]);

  if(![view.layer isKindOfClass:[CAMetalLayer class]])
  {
    [view setLayer:[CAMetalLayer layer]];
    [view setWantsLayer:YES];
  }

  NSSize backing = [view convertSizeToBacking:view.bounds.size];
  resizeNSViewMetalLayer(handle, lround(backing.width), lround(backing.height));
  return view.layer;
}
