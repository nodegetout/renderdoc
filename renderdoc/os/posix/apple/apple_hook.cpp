/******************************************************************************
 * The MIT License (MIT)
 *
 * Copyright (c) 2016-2026 Baldur Karlsson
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

#include <dlfcn.h>
#include <stddef.h>
#include <algorithm>
#include <map>
#include <set>
#include "api/replay/stringise.h"
#include "common/common.h"
#include "common/threading.h"
#include "hooks/hooks.h"
#include "strings/string_utils.h"

struct HookState
{
  Threading::CriticalSection lock;
  std::map<rdcstr, rdcarray<FunctionLoadCallback>> libraryCallbacks;
  std::set<rdcstr> libraryHooks;
  rdcarray<FunctionHook> functionHooks;
  std::set<void *> libraryHandles;
  std::map<rdcstr, void *> realSymbols;
};

static HookState &GetHookState()
{
  // dyld interposition can still be active on other threads during process shutdown.
  static HookState *const state = new HookState;
  return *state;
}

void *interposed_dlopen(const char *filename, int flag)
{
  void *handle = dlopen(filename, flag);

  rdcstr baseFilename = filename ? get_basename(rdcstr(filename)) : "";

  {
    HookState &state = GetHookState();
    SCOPED_LOCK(state.lock);

    // we don't redirect to ourselves, but we do remember this handle so we can intercept any
    // subsequent dlsym calls.
    if(state.libraryHooks.find(baseFilename) != state.libraryHooks.end())
      state.libraryHandles.insert(handle);
  }

  return handle;
}

void *interposed_dlsym(void *handle, const char *name)
{
  {
    HookState &state = GetHookState();
    SCOPED_LOCK(state.lock);
    if(state.libraryHandles.find(handle) != state.libraryHandles.end())
    {
      for(FunctionHook &hook : state.functionHooks)
        if(hook.function == name)
          return hook.hook;
    }
  }

  return dlsym(handle, name);
}

struct interposer
{
  const void *replacment;
  const void *replacee;
};

__attribute__((used)) static interposer dlfuncs[] __attribute__((section("__DATA,__interpose"))) = {
    {(const void *)(unsigned long)&interposed_dlsym, (const void *)(unsigned long)&dlsym},
    {(const void *)(unsigned long)&interposed_dlopen, (const void *)(unsigned long)&dlopen},
};

void LibraryHooks::BeginHookRegistration()
{
  // nothing to do
}

bool LibraryHooks::Detect(const char *identifier)
{
  return dlsym(RTLD_DEFAULT, identifier) != NULL;
}

void LibraryHooks::RemoveHooks()
{
  RDCERR("Removing hooks is not possible on this platform");
}

void LibraryHooks::ReplayInitialise()
{
  // nothing to do
}

void LibraryHooks::EndHookRegistration()
{
  HookState &state = GetHookState();

  // process libraries with callbacks by loading them if necessary (though we should be linked to
  // them for the dyld interposing)
  for(auto it = state.libraryCallbacks.begin(); it != state.libraryCallbacks.end(); ++it)
  {
    rdcstr libName = it->first;
    void *handle = dlopen(libName.c_str(), RTLD_NOW | RTLD_GLOBAL);

    if(handle)
    {
      for(FunctionLoadCallback cb : it->second)
        if(cb)
          cb(handle, libName.c_str());

      // don't call callbacks again if the library is dlopen'd again
      it->second.clear();
    }
  }

  // get the original pointers for all hooks now. All of the ones we will be able to get should now
  // be available in the default namespace straight away
  for(FunctionHook &hook : state.functionHooks)
  {
    if(hook.orig && *hook.orig == NULL)
    {
      // Try to get direct compile time function pointer before using dlsym
      auto it = state.realSymbols.find(hook.function);
      if(it != state.realSymbols.end())
      {
        *hook.orig = it->second;
      }
      if(*hook.orig == NULL)
      {
        *hook.orig = dlsym(RTLD_NEXT, hook.function.c_str());
      }
      RDCASSERT(*hook.orig != hook.hook, hook.function);
    }
  }
}

void LibraryHooks::Refresh()
{
  // don't need to refresh on mac
}

void LibraryHooks::RegisterFunctionHook(const char *libraryName, const FunctionHook &hook)
{
  // we don't use the library name
  (void)libraryName;

  HookState &state = GetHookState();
  SCOPED_LOCK(state.lock);
  state.functionHooks.push_back(hook);
}

void LibraryHooks::RegisterLibraryHook(char const *name, FunctionLoadCallback cb)
{
  HookState &state = GetHookState();
  SCOPED_LOCK(state.lock);

  // we match by basename for library hooks
  state.libraryHooks.insert(get_basename(rdcstr(name)));

  if(cb)
    state.libraryCallbacks[name].push_back(cb);
}

void LibraryHooks::IgnoreLibrary(const char *libraryName)
{
}

// android only hooking functions, not used on apple
ScopedSuppressHooking::ScopedSuppressHooking()
{
}

ScopedSuppressHooking::~ScopedSuppressHooking()
{
}

void AppleRegisterRealSymbol(const char *functionName, void *address)
{
  GetHookState().realSymbols[functionName] = address;
}
