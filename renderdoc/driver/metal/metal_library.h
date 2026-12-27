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

#pragma once

#include "metal_common.h"

struct MetalFunctionConstantWrite
{
  enum class Kind : uint32_t
  {
    Indexed,
    Named,
    Range,
  };

  Kind kind = Kind::Indexed;
  MTL::DataType type = MTL::DataTypeNone;
  uint64_t index = 0;
  uint64_t count = 1;
  rdcstr name;
  bytebuf bytes;
};

DECLARE_REFLECTION_STRUCT(MetalFunctionConstantWrite);
DECLARE_REFLECTION_ENUM(MetalFunctionConstantWrite::Kind);

size_t MetalFunctionConstantSize(MTL::DataType type);

class WrappedMTLLibrary : public WrappedMTLObject
{
public:
  WrappedMTLLibrary(MTL::Library *realMTLLibrary, ResourceId objId,
                    WrappedMTLDevice *wrappedMTLDevice);

  DECLARE_FUNCTION_WITH_RETURN_SERIALISED(WrappedMTLFunction *, newFunctionWithName,
                                          NS::String *functionName);

  WrappedMTLFunction *newFunctionWithConstants(NS::String *functionName,
                                               MTL::FunctionConstantValues *values,
                                               NS::Error **error, bool tracked,
                                               const rdcarray<MetalFunctionConstantWrite> &writes);

  template <typename SerialiserType>
  bool Serialise_newFunctionWithConstants(SerialiserType &ser, WrappedMTLFunction *function,
                                          NS::String *FunctionName, bool HasValues, bool Tracked,
                                          const rdcarray<MetalFunctionConstantWrite> &WriteHistory);

  enum
  {
    TypeEnum = eResLibrary
  };

private:
};
