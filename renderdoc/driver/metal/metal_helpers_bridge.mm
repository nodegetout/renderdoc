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

#include "metal_resources.h"
#include "metal_types_bridge.h"

static id RealMetalObject(ObjCBridgeMetalObject *bridge)
{
  return (id)((WrappedMTLObject *)bridge)->m_Real;
}

@implementation ObjCBridgeMetalObject

- (instancetype)retain
{
  [RealMetalObject(self) retain];
  return self;
}

- (oneway void)release
{
  [RealMetalObject(self) release];
}

- (instancetype)autorelease
{
  [RealMetalObject(self) autorelease];
  return self;
}

- (NSUInteger)retainCount
{
  return [RealMetalObject(self) retainCount];
}

- (BOOL)respondsToSelector:(SEL)selector
{
  return [super respondsToSelector:selector] || [RealMetalObject(self) respondsToSelector:selector];
}

@end

// The real Metal object owns this sentinel. The sentinel does not retain the bridge, because
// retaining the bridge retains the real object. Metal deallocates the sentinel after its own
// final release, at which point no client can still own the bridge.
@interface ObjCMetalBridgeLifetime : NSObject
{
@public
  ObjCBridgeMetalObject *m_Bridge;
}
@end

@implementation ObjCMetalBridgeLifetime

- (void)dealloc
{
  [m_Bridge dealloc];
  [super dealloc];
}

@end

void AttachObjCBridgeLifetime(id real, id bridge)
{
  ObjCMetalBridgeLifetime *lifetime = [[ObjCMetalBridgeLifetime alloc] init];
  lifetime->m_Bridge = bridge;
  objc_setAssociatedObject(real, bridge, lifetime, OBJC_ASSOCIATION_RETAIN);
  [lifetime release];
}

@interface ObjCTrackedCAMetalLayer : NSObject
@end

@implementation ObjCTrackedCAMetalLayer

// Silence compiler warning
// error: method possibly missing a [super dealloc] call [-Werror,-Wobjc-missing-super-calls]
#pragma clang diagnostic push
#pragma clang diagnostic ignored "-Wobjc-missing-super-calls"
- (void)dealloc
{
  ((TrackedCAMetalLayer *)self)->StopTracking();
}
#pragma clang diagnostic pop
@end
