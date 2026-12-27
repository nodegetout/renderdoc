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
#include "metal_device.h"
#include "metal_function.h"

WrappedMTLLibrary::WrappedMTLLibrary(MTL::Library *realMTLLibrary, ResourceId objId,
                                     WrappedMTLDevice *wrappedMTLDevice)
    : WrappedMTLObject(realMTLLibrary, objId, wrappedMTLDevice, wrappedMTLDevice->GetStateRef())
{
  if(realMTLLibrary && objId != ResourceId())
    AllocateObjCBridge(this);
}

template <typename SerialiserType>
bool WrappedMTLLibrary::Serialise_newFunctionWithName(SerialiserType &ser,
                                                      WrappedMTLFunction *function,
                                                      NS::String *FunctionName)
{
  SERIALISE_ELEMENT_LOCAL(Library, this);
  SERIALISE_ELEMENT_LOCAL(Function, GetResID(function)).TypedAs("MTLFunction"_lit);
  SERIALISE_ELEMENT(FunctionName).Important();

  SERIALISE_CHECK_READ_ERRORS();

  // TODO: implement RD MTL replay
  if(IsReplayingAndReading())
  {
    if(!Library)
      return false;
    MTL::Function *realMTLFunction = Unwrap(Library)->newFunction(FunctionName);
    if(!realMTLFunction)
      return false;
    WrappedMTLFunction *wrappedMTLFunction;
    GetResourceManager()->WrapResource(Function, realMTLFunction, wrappedMTLFunction);
    m_Device->AddResource(Function, ResourceType::Shader, "Function");
    m_Device->DerivedResource(Library, Function);
  }
  return true;
}

WrappedMTLFunction *WrappedMTLLibrary::newFunctionWithName(NS::String *functionName)
{
  MTL::Function *realMTLFunction;
  SERIALISE_TIME_CALL(realMTLFunction = Unwrap(this)->newFunction(functionName));
  if(!realMTLFunction)
    return NULL;

  WrappedMTLFunction *wrappedMTLFunction;
  ResourceId id =
      GetResourceManager()->WrapResource(ResourceId(), realMTLFunction, wrappedMTLFunction);

  if(IsCaptureMode(m_State))
  {
    Chunk *chunk = NULL;
    {
      CACHE_THREAD_SERIALISER();
      SCOPED_SERIALISE_CHUNK(MetalChunk::MTLLibrary_newFunctionWithName);
      Serialise_newFunctionWithName(ser, wrappedMTLFunction, functionName);
      chunk = scope.Get();
    }
    MetalResourceRecord *record = GetResourceManager()->AddResourceRecord(wrappedMTLFunction);
    record->AddChunk(chunk);
    record->AddParent(GetRecord(this));
  }
  else
  {
    // TODO: implement RD MTL replay
  }
  return wrappedMTLFunction;
}

INSTANTIATE_FUNCTION_WITH_RETURN_SERIALISED(WrappedMTLLibrary, WrappedMTLFunction *function,
                                            newFunctionWithName, NS::String *functionName);

template <>
rdcstr DoStringise(const MetalFunctionConstantWrite::Kind &el)
{
  BEGIN_ENUM_STRINGISE(MetalFunctionConstantWrite::Kind);
  {
    STRINGISE_ENUM_CLASS(Indexed);
    STRINGISE_ENUM_CLASS(Named);
    STRINGISE_ENUM_CLASS(Range);
  }
  END_ENUM_STRINGISE();
}

template <typename SerialiserType>
void DoSerialise(SerialiserType &ser, MetalFunctionConstantWrite &el)
{
  SERIALISE_MEMBER(kind);
  SERIALISE_ELEMENT_LOCAL(type, uint64_t(el.type));
  if(ser.IsReading())
    el.type = MTL::DataType(type);
  SERIALISE_MEMBER(index);
  SERIALISE_MEMBER(count);
  SERIALISE_MEMBER(name);
  SERIALISE_MEMBER(bytes);
}

size_t MetalFunctionConstantSize(MTL::DataType type)
{
  // Metal uses MSL vector storage sizes, including the alignment padding in three-component
  // vectors. Preserve the same stride for every element of an indexed range.
  constexpr struct
  {
    MTL::DataType scalar;
    size_t size;
  } groups[] = {
      {MTL::DataTypeFloat, 4}, {MTL::DataTypeHalf, 2},  {MTL::DataTypeInt, 4},
      {MTL::DataTypeUInt, 4},  {MTL::DataTypeShort, 2}, {MTL::DataTypeUShort, 2},
      {MTL::DataTypeChar, 1},  {MTL::DataTypeUChar, 1}, {MTL::DataTypeBool, 1},
      {MTL::DataTypeLong, 8},  {MTL::DataTypeULong, 8}, {MTL::DataTypeBFloat, 2},
  };
  constexpr size_t components[] = {1, 2, 4, 4};
  for(auto group : groups)
  {
    if(type >= group.scalar && type <= group.scalar + 3)
      return group.size * components[type - group.scalar];
  }
  return 0;
}

template <typename SerialiserType>
bool WrappedMTLLibrary::Serialise_newFunctionWithConstants(
    SerialiserType &ser, WrappedMTLFunction *function, NS::String *FunctionName, bool HasValues,
    bool Tracked, const rdcarray<MetalFunctionConstantWrite> &WriteHistory)
{
  SERIALISE_ELEMENT_LOCAL(Library, this);
  SERIALISE_ELEMENT_LOCAL(Function, GetResID(function)).TypedAs("MTLFunction"_lit);
  SERIALISE_ELEMENT(FunctionName).Important();
  SERIALISE_ELEMENT(HasValues);
  SERIALISE_ELEMENT(Tracked);
  SERIALISE_ELEMENT_LOCAL(Writes, WriteHistory);

  SERIALISE_CHECK_READ_ERRORS();

  if(IsReplayingAndReading())
  {
    if(!Library || !Tracked)
    {
      RDCERR("Cannot replay Metal function %s: function constant values were not observed",
             FunctionName ? FunctionName->utf8String() : "<unknown>");
      return false;
    }

    MTL::FunctionConstantValues *values =
        HasValues ? MTL::FunctionConstantValues::alloc()->init()->autorelease() : NULL;
    for(const MetalFunctionConstantWrite &write : Writes)
    {
      size_t size = MetalFunctionConstantSize(write.type);
      if(!values || !size || write.count > SIZE_MAX / size || write.bytes.size() != write.count * size)
        return false;

      switch(write.kind)
      {
        case MetalFunctionConstantWrite::Kind::Indexed:
          if(write.count != 1)
            return false;
          values->setConstantValue(write.bytes.data(), write.type, write.index);
          break;
        case MetalFunctionConstantWrite::Kind::Named:
        {
          if(write.count != 1)
            return false;
          NS::String *name = NS::String::alloc()->init(
              (void *)write.name.c_str(), write.name.size(), NS::UTF8StringEncoding, false);
          if(!name)
            return false;
          values->setConstantValue(write.bytes.data(), write.type, name);
          name->release();
          break;
        }
        case MetalFunctionConstantWrite::Kind::Range:
          if(write.count > UINT64_MAX - write.index)
            return false;
          values->setConstantValues(write.bytes.data(), write.type,
                                    NS::Range(write.index, write.count));
          break;
        default: return false;
      }
    }

    NS::Error *error = NULL;
    MTL::Function *real = Unwrap(Library)->newFunction(FunctionName, values, &error);
    if(!real)
    {
      RDCERR("Could not recreate specialized Metal function %s: %s", FunctionName->utf8String(),
             error ? error->localizedDescription()->utf8String() : "<no Metal error>");
      return false;
    }

    WrappedMTLFunction *wrapped;
    GetResourceManager()->WrapResource(Function, real, wrapped);
    m_Device->AddResource(Function, ResourceType::Shader, "Specialized Function");
    m_Device->DerivedResource(Library, Function);
  }
  return true;
}

WrappedMTLFunction *WrappedMTLLibrary::newFunctionWithConstants(
    NS::String *functionName, MTL::FunctionConstantValues *values, NS::Error **error, bool tracked,
    const rdcarray<MetalFunctionConstantWrite> &writes)
{
  MTL::Function *real;
  SERIALISE_TIME_CALL(real = Unwrap(this)->newFunction(functionName, values, error));
  if(!real)
    return NULL;

  WrappedMTLFunction *wrapped;
  GetResourceManager()->WrapResource(ResourceId(), real, wrapped);
  if(IsCaptureMode(m_State))
  {
    if(!tracked)
      RDCERR("Metal function %s uses function constants without a complete setter history",
             functionName->utf8String());
    CACHE_THREAD_SERIALISER();
    SCOPED_SERIALISE_CHUNK(MetalChunk::MTLLibrary_newFunctionWithName_constantValues);
    Serialise_newFunctionWithConstants(ser, wrapped, functionName, values != NULL, tracked, writes);
    MetalResourceRecord *record = GetResourceManager()->AddResourceRecord(wrapped);
    record->AddChunk(scope.Get());
    record->AddParent(GetRecord(this));
  }
  return wrapped;
}

INSTANTIATE_FUNCTION_WITH_RETURN_SERIALISED(WrappedMTLLibrary, WrappedMTLFunction *function,
                                            newFunctionWithConstants, NS::String *FunctionName,
                                            bool HasValues, bool Tracked,
                                            const rdcarray<MetalFunctionConstantWrite> &WriteHistory);
