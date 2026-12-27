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

#include "metal_compute.h"
#include "metal_buffer.h"
#include "metal_function.h"
#include "metal_types_bridge.h"

#pragma clang diagnostic push
#pragma clang diagnostic ignored "-Wobjc-missing-super-calls"
#pragma clang diagnostic ignored "-Wprotocol"
#pragma clang diagnostic ignored "-Wobjc-protocol-property-synthesis"

// These wrappers forward Metal properties and APIs outside the compute capture path.
@implementation ObjCBridgeMTLComputePipelineState

- (id<MTLComputePipelineState>)real
{
  return (id<MTLComputePipelineState>)Unwrap(GetWrapped(self));
}

- (void)dealloc
{
  DeallocateObjCBridge(GetWrapped(self));
}

- (id<MTLDevice>)device
{
  return (id<MTLDevice>)GetWrapped(self)->GetDevice();
}

- (BOOL)respondsToSelector:(SEL)selector
{
  return [super respondsToSelector:selector] || [self.real respondsToSelector:selector];
}

- (NSMethodSignature *)methodSignatureForSelector:(SEL)selector
{
  return [(id)self.real methodSignatureForSelector:selector];
}

- (void)forwardInvocation:(NSInvocation *)invocation
{
  [invocation invokeWithTarget:self.real];
}

@end

@implementation ObjCBridgeMTLComputeCommandEncoder

- (id<MTLComputeCommandEncoder>)real
{
  return (id<MTLComputeCommandEncoder>)Unwrap(GetWrapped(self));
}

- (void)dealloc
{
  DeallocateObjCBridge(GetWrapped(self));
}

- (id<MTLDevice>)device
{
  return (id<MTLDevice>)GetWrapped(self)->GetDevice();
}

- (NSString *)label
{
  return self.real.label;
}

- (void)setLabel:(NSString *)label
{
  self.real.label = label;
}

- (void)insertDebugSignpost:(NSString *)name
{
  [self.real insertDebugSignpost:name];
}

- (void)pushDebugGroup:(NSString *)name
{
  [self.real pushDebugGroup:name];
}

- (void)popDebugGroup
{
  [self.real popDebugGroup];
}

- (MTLDispatchType)dispatchType
{
  return self.real.dispatchType;
}

- (void)endEncoding
{
  GetWrapped(self)->endEncoding();
}

- (void)setComputePipelineState:(id<MTLComputePipelineState>)pipeline
{
  if(object_getClass(pipeline) == [ObjCBridgeMTLComputePipelineState class])
  {
    GetWrapped(self)->setComputePipelineState(
        GetWrapped((ObjCBridgeMTLComputePipelineState *)pipeline));
  }
  else
  {
    GetWrapped(self)->UnsupportedCall(sel_getName(_cmd));
    [self.real setComputePipelineState:pipeline];
  }
}

- (void)setTexture:(id<MTLTexture>)texture atIndex:(NSUInteger)index
{
  if(!texture || object_getClass(texture) == [ObjCBridgeMTLTexture class])
  {
    GetWrapped(self)->setTexture(GetWrapped((ObjCBridgeMTLTexture *)texture), index);
  }
  else
  {
    GetWrapped(self)->UnsupportedCall(sel_getName(_cmd));
    [self.real setTexture:texture atIndex:index];
  }
}

- (void)dispatchThreadgroups:(MTLSize)groups threadsPerThreadgroup:(MTLSize)threads
{
  GetWrapped(self)->dispatchThreadgroups(MTL::Size(groups.width, groups.height, groups.depth),
                                         MTL::Size(threads.width, threads.height, threads.depth));
}

- (BOOL)respondsToSelector:(SEL)selector
{
  return [super respondsToSelector:selector] || [self.real respondsToSelector:selector];
}

- (NSMethodSignature *)methodSignatureForSelector:(SEL)selector
{
  return [(id)self.real methodSignatureForSelector:selector];
}

- (void)forwardInvocation:(NSInvocation *)invocation
{
  GetWrapped(self)->UnsupportedCall(sel_getName(invocation.selector));
  NSMethodSignature *signature = invocation.methodSignature;
  for(NSUInteger i = 2; i < signature.numberOfArguments; i++)
  {
    if([signature getArgumentTypeAtIndex:i][0] != '@')
      continue;
    id resource = nil;
    [invocation getArgument:&resource atIndex:i];
    Class cls = object_getClass(resource);
    if(cls == [ObjCBridgeMTLBuffer class])
      resource = (id)Unwrap(GetWrapped((ObjCBridgeMTLBuffer *)resource));
    else if(cls == [ObjCBridgeMTLTexture class])
      resource = (id)Unwrap(GetWrapped((ObjCBridgeMTLTexture *)resource));
    else
      continue;
    [invocation setArgument:&resource atIndex:i];
  }
  [invocation invokeWithTarget:self.real];
}

@end
#pragma clang diagnostic pop
