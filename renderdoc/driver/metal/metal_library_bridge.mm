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

#include "metal_library.h"
#include "metal_types_bridge.h"

#import <objc/runtime.h>

@interface RDocMetalFunctionConstantHistory : NSObject
{
@public
  bool complete;
  rdcarray<MetalFunctionConstantWrite> writes;
}
@end
@implementation RDocMetalFunctionConstantHistory
@end

namespace
{
char historyKey;
Class observedClass;
id (*originalInit)(id, SEL);
id (*originalCopy)(id, SEL, NSZone *);
void (*originalReset)(id, SEL);
void (*originalIndexed)(id, SEL, const void *, MTLDataType, NSUInteger);
void (*originalNamed)(id, SEL, const void *, MTLDataType, NSString *);
void (*originalRange)(id, SEL, const void *, MTLDataType, NSRange);

RDocMetalFunctionConstantHistory *History(id object)
{
  if(!object || object_getClass(object) != observedClass)
    return nil;
  return objc_getAssociatedObject(object, &historyKey);
}

void SetHistory(id object, RDocMetalFunctionConstantHistory *source)
{
  if(!object || object_getClass(object) != observedClass)
    return;

  auto *history = [RDocMetalFunctionConstantHistory new];
  history->complete = source ? source->complete : true;
  if(source)
    history->writes = source->writes;
  objc_setAssociatedObject(object, &historyKey, history, OBJC_ASSOCIATION_RETAIN);
  [history release];
}

id TrackInit(id self, SEL sel)
{
  id object = originalInit(self, sel);
  SetHistory(object, nil);
  return object;
}

id TrackCopy(id self, SEL sel, NSZone *zone)
{
  @synchronized(self)
  {
    id copy = originalCopy(self, sel, zone);
    if(copy != self && copy && object_getClass(copy) == observedClass)
    {
      auto *history = History(self);
      if(history)
        SetHistory(copy, history);
      else
        objc_setAssociatedObject(copy, &historyKey, nil, OBJC_ASSOCIATION_RETAIN);
    }
    return copy;
  }
}

void TrackReset(id self, SEL sel)
{
  @synchronized(self)
  {
    originalReset(self, sel);
    SetHistory(self, nil);
  }
}

void RecordWrite(id self, MetalFunctionConstantWrite write, const void *values)
{
  auto *history = History(self);
  if(!history || !history->complete)
    return;

  if(write.count == 0)
    return;

  size_t size = MetalFunctionConstantSize(write.type);
  if(!size || !values || write.count > SIZE_MAX / size)
  {
    history->complete = false;
    return;
  }

  write.bytes.assign((const byte *)values, size * write.count);
  history->writes.push_back(std::move(write));
}

void TrackIndexed(id self, SEL sel, const void *value, MTLDataType type, NSUInteger index)
{
  @synchronized(self)
  {
    originalIndexed(self, sel, value, type, index);
    MetalFunctionConstantWrite write;
    write.type = (MTL::DataType)type;
    write.index = index;
    RecordWrite(self, std::move(write), value);
  }
}

void TrackNamed(id self, SEL sel, const void *value, MTLDataType type, NSString *name)
{
  @synchronized(self)
  {
    originalNamed(self, sel, value, type, name);
    auto *history = History(self);
    if(!history || !history->complete)
      return;

    const char *utf8 = [name UTF8String];
    if(!utf8)
    {
      history->complete = false;
      return;
    }
    MetalFunctionConstantWrite write;
    write.kind = MetalFunctionConstantWrite::Kind::Named;
    write.type = (MTL::DataType)type;
    write.name.assign(utf8, [name lengthOfBytesUsingEncoding:NSUTF8StringEncoding]);
    RecordWrite(self, std::move(write), value);
  }
}

void TrackRange(id self, SEL sel, const void *values, MTLDataType type, NSRange range)
{
  @synchronized(self)
  {
    originalRange(self, sel, values, type, range);
    MetalFunctionConstantWrite write;
    write.kind = MetalFunctionConstantWrite::Kind::Range;
    write.type = (MTL::DataType)type;
    write.index = range.location;
    write.count = range.length;
    RecordWrite(self, std::move(write), values);
  }
}

template <typename Func>
void Replace(Class cls, SEL sel, Func replacement, Func &original)
{
  Method method = class_getInstanceMethod(cls, sel);
  original = reinterpret_cast<Func>(method_getImplementation(method));
  class_replaceMethod(cls, sel, reinterpret_cast<IMP>(replacement), method_getTypeEncoding(method));
}
}

void InstallMetalFunctionConstantTracking()
{
  @autoreleasepool
  {
    // Metal can return a concrete subclass from the public constructor. Observe that class's
    // documented setters, constructor and NSCopying implementation without depending on its
    // name, ivar layout, or private API.
    MTLFunctionConstantValues *sample = [MTLFunctionConstantValues new];
    observedClass = object_getClass(sample);
    [sample release];
    if(!observedClass)
    {
      RDCERR("Could not identify the Metal function constant values implementation");
      return;
    }

    Replace(observedClass, @selector(init), TrackInit, originalInit);
    Replace(observedClass, @selector(copyWithZone:), TrackCopy, originalCopy);
    Replace(observedClass, @selector(reset), TrackReset, originalReset);
    Replace(observedClass, @selector(setConstantValue:type:atIndex:), TrackIndexed, originalIndexed);
    Replace(observedClass, @selector(setConstantValue:type:withName:), TrackNamed, originalNamed);
    Replace(observedClass, @selector(setConstantValues:type:withRange:), TrackRange, originalRange);
  }
}

// Bridge for MTLLibrary
@implementation ObjCBridgeMTLLibrary

// ObjCBridgeMTLLibrary specific
- (id<MTLLibrary>)real
{
  return id<MTLLibrary>(Unwrap(GetWrapped(self)));
}

// Silence compiler warning
// error: method possibly missing a [super dealloc] call [-Werror,-Wobjc-missing-super-calls]
#pragma clang diagnostic push
#pragma clang diagnostic ignored "-Wobjc-missing-super-calls"
- (void)dealloc
{
  DeallocateObjCBridge(GetWrapped(self));
}
#pragma clang diagnostic pop

// Use the real MTLLibrary to find methods from messages
- (NSMethodSignature *)methodSignatureForSelector:(SEL)aSelector
{
  id fwd = self.real;
  return [fwd methodSignatureForSelector:aSelector];
}

// Forward any unknown messages to the real MTLLibrary
- (void)forwardInvocation:(NSInvocation *)invocation
{
  SEL aSelector = [invocation selector];

  if([self.real respondsToSelector:aSelector])
    [invocation invokeWithTarget:self.real];
  else
    [super forwardInvocation:invocation];
}

// MTLLibrary : based on the protocol defined in
// Xcode.app/Contents/Developer/Platforms/MacOSX.platform/Developer/SDKs/MacOSX27.0.sdk/System/Library/Frameworks/Metal.framework/Headers/MTLLibrrary.h

- (NSString *)label
{
  return self.real.label;
}

- (void)setLabel:value
{
  self.real.label = value;
}

- (id<MTLDevice>)device
{
  return id<MTLDevice>(GetWrapped(self)->GetDevice());
}

- (nullable id<MTLFunction>)newFunctionWithName:(NSString *)functionName
{
  return id<MTLFunction>(GetWrapped(self)->newFunctionWithName((NS::String *)functionName));
}

- (nullable id<MTLFunction>)newFunctionWithName:(NSString *)name
                                 constantValues:(MTLFunctionConstantValues *)constantValues
                                          error:(__autoreleasing NSError **)error
    API_AVAILABLE(macos(10.12), ios(10.0))
{
  @synchronized(constantValues)
  {
    auto *history = History(constantValues);
    bool tracked = !constantValues || (history && history->complete);
    const rdcarray<MetalFunctionConstantWrite> empty;
    return id<MTLFunction>(GetWrapped(self)->newFunctionWithConstants(
        (NS::String *)name, (MTL::FunctionConstantValues *)constantValues, (NS::Error **)error,
        tracked, tracked && history ? history->writes : empty));
  }
}

- (void)newFunctionWithName:(NSString *)name
             constantValues:(MTLFunctionConstantValues *)constantValues
          completionHandler:(void (^)(id<MTLFunction> __nullable function,
                                      NSError *__nullable error))completionHandler
    API_AVAILABLE(macos(10.12), ios(10.0))
{
  METAL_NOT_HOOKED();
  return [self.real newFunctionWithName:name
                         constantValues:constantValues
                      completionHandler:completionHandler];
}

#if __MAC_OS_X_VERSION_MAX_ALLOWED >= __MAC_26_0
- (MTLFunctionReflection *)reflectionForFunctionWithName:(NSString *)functionName
    API_AVAILABLE(macos(26.0), ios(26.0))
{
  METAL_NOT_HOOKED();
  return [self.real reflectionForFunctionWithName:functionName];
}
#endif

- (void)newFunctionWithDescriptor:(nonnull MTLFunctionDescriptor *)descriptor
                completionHandler:(void (^)(id<MTLFunction> __nullable function,
                                            NSError *__nullable error))completionHandler
    API_AVAILABLE(macos(11.0), ios(14.0))
{
  METAL_NOT_HOOKED();
  return [self.real newFunctionWithDescriptor:descriptor completionHandler:completionHandler];
}

- (nullable id<MTLFunction>)newFunctionWithDescriptor:(nonnull MTLFunctionDescriptor *)descriptor
                                                error:(__autoreleasing NSError **)error
    API_AVAILABLE(macos(11.0), ios(14.0))
{
  METAL_NOT_HOOKED();
  return [self.real newFunctionWithDescriptor:descriptor error:error];
}

- (void)newIntersectionFunctionWithDescriptor:(nonnull MTLIntersectionFunctionDescriptor *)descriptor
                            completionHandler:(void (^)(id<MTLFunction> __nullable function,
                                                        NSError *__nullable error))completionHandler
    API_AVAILABLE(macos(11.0), ios(14.0))
{
  METAL_NOT_HOOKED();
  return [self.real newIntersectionFunctionWithDescriptor:descriptor
                                        completionHandler:completionHandler];
}

- (nullable id<MTLFunction>)newIntersectionFunctionWithDescriptor:
                                (nonnull MTLIntersectionFunctionDescriptor *)descriptor
                                                            error:(__autoreleasing NSError **)error
    API_AVAILABLE(macos(11.0), ios(14.0))
{
  METAL_NOT_HOOKED();
  return [self.real newIntersectionFunctionWithDescriptor:descriptor error:error];
}

- (NSArray<NSString *> *)functionNames
{
  return self.real.functionNames;
}

- (MTLLibraryType)type API_AVAILABLE(macos(11.0), ios(14.0))
{
  return self.real.type;
}

- (NSString *)installName API_AVAILABLE(macos(11.0), ios(14.0))
{
  return self.real.installName;
}

@end
