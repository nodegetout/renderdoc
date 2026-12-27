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

#include "metal_apple_trace.h"
#include <algorithm>
#include <filesystem>
#include <fstream>
#include <map>
#include <memory>
#include <set>
#include "serialise/rdcfile.h"

namespace fs = std::filesystem;
namespace
{
constexpr size_t MaxPathBytes = 4096;
constexpr size_t MaxEntries = 1024 * 1024;
constexpr uint64_t DirectoryEntry = UINT64_MAX;
constexpr uint64_t FileAliasEntry = UINT64_MAX - 1;
constexpr size_t CopyBufferSize = 1024 * 1024;

bool ValidMember(const std::string &name)
{
  if(name.empty() || name.size() >= MaxPathBytes || name.front() == '/' || name.back() == '/' ||
     name.find('\0') != std::string::npos || name.find('\\') != std::string::npos ||
     name.find("//") != std::string::npos)
    return false;

  for(const auto &part : fs::path(name))
    if(part == "." || part == "..")
      return false;
  return true;
}
}

RDResult MetalWriteAppleTrace(RDCFile *rdc, const rdcstr &traceDirectory)
{
  std::error_code ec;
  const fs::path root(traceDirectory.c_str());
  const fs::path canonicalRoot = fs::canonical(root, ec);
  if(ec)
    RETURN_ERROR_RESULT(ResultCode::FileIOFailed, "Cannot locate the completed Metal capture");
  rdcarray<rdcstr> members;
  std::map<rdcstr, rdcstr> aliases;
  fs::recursive_directory_iterator it(root, ec), end;
  for(; !ec && it != end; it.increment(ec))
  {
    const auto type = it->symlink_status(ec).type();
    if(ec || (type != fs::file_type::regular && type != fs::file_type::directory &&
              type != fs::file_type::symlink))
      RETURN_ERROR_RESULT(ResultCode::FileIOFailed, "Unsupported member in the Metal capture");
    std::string name = it->path().lexically_relative(root).generic_string();
    if(!ValidMember(name) || members.size() >= MaxEntries)
      RETURN_ERROR_RESULT(ResultCode::FileIOFailed, "Invalid member in the Metal capture");
    // Apple deduplicates identical texture payloads using relative symlinks. Serialize only
    // references to ordinary files inside this completed bundle, never arbitrary link text.
    if(type == fs::file_type::symlink)
    {
      fs::path target = fs::canonical(it->path(), ec);
      if(ec || !fs::is_regular_file(target, ec) || ec)
        RETURN_ERROR_RESULT(ResultCode::FileIOFailed, "Invalid Metal trace alias: %s", name.c_str());
      const std::string relative = target.lexically_relative(canonicalRoot).generic_string();
      if(!ValidMember(relative))
        RETURN_ERROR_RESULT(ResultCode::FileIOFailed, "External Metal trace alias: %s", name.c_str());
      aliases[name.c_str()] = relative.c_str();
    }
    members.push_back(name.c_str());
  }
  if(ec || members.empty())
    RETURN_ERROR_RESULT(ResultCode::FileIOFailed, "Cannot read the completed Metal capture");
  std::sort(members.begin(), members.end());

  SectionProperties props;
  props.type = SectionType::FrameCapture;
  props.flags = SectionFlags::LZ4Compressed;
  props.version = MetalAppleTraceVersion;
  std::unique_ptr<StreamWriter> out(rdc->WriteSection(props));
  if(!out || !out->Write(uint32_t(members.size())))
    RETURN_ERROR_RESULT(ResultCode::FileIOFailed, "Cannot create the Metal frame section");
  bytebuf buffer;
  buffer.resize(CopyBufferSize);
  for(const rdcstr &name : members)
  {
    const fs::path path = root / name.c_str();
    const bool directory = fs::is_directory(path, ec);
    const auto alias = aliases.find(name);
    const uint64_t size = alias != aliases.end() ? FileAliasEntry
                           : directory           ? DirectoryEntry
                                                 : fs::file_size(path, ec);
    if(ec || !out->Write(uint32_t(name.size())) || !out->Write(name.c_str(), name.size()) ||
       !out->Write(size))
      RETURN_ERROR_RESULT(ResultCode::FileIOFailed, "Cannot store Metal trace member %s", name.c_str());
    if(alias != aliases.end())
    {
      const rdcstr &target = alias->second;
      if(!out->Write(uint32_t(target.size())) || !out->Write(target.c_str(), target.size()))
        RETURN_ERROR_RESULT(ResultCode::FileIOFailed, "Cannot store Metal trace alias %s", name.c_str());
      continue;
    }
    if(directory)
      continue;

    std::ifstream file(path, std::ios::binary);
    if(!file)
      RETURN_ERROR_RESULT(ResultCode::FileIOFailed, "Cannot open Metal trace member %s", name.c_str());
    for(uint64_t left = size; left > 0;)
    {
      const size_t amount = size_t(RDCMIN<uint64_t>(left, buffer.size()));
      if(!file.read((char *)buffer.data(), amount) || !out->Write(buffer.data(), amount))
        RETURN_ERROR_RESULT(ResultCode::FileIOFailed, "Cannot copy Metal trace member %s", name.c_str());
      left -= amount;
    }
  }
  if(!out->Finish() || out->IsErrored())
    RETURN_ERROR_RESULT(ResultCode::FileIOFailed, "Could not finish the Metal frame section");
  out.reset();
  return rdc->Error();
}

RDResult MetalReadAppleTrace(RDCFile *rdc, const rdcstr &emptyDirectory)
{
  const fs::path root(emptyDirectory.c_str());
  std::error_code ec;
  if(fs::symlink_status(root, ec).type() != fs::file_type::directory || ec ||
     !fs::is_empty(root, ec) || ec)
    RETURN_ERROR_RESULT(ResultCode::FileIOFailed, "Metal trace replay needs an empty private directory");

  int section = rdc->SectionIndex(SectionType::FrameCapture);
  if(section < 0 || rdc->GetSectionProperties(section).version != MetalAppleTraceVersion)
    RETURN_ERROR_RESULT(ResultCode::FileCorrupted, "Missing Apple GPU trace frame section");

  std::unique_ptr<StreamReader> in(rdc->ReadSection(section));
  uint32_t count = 0;
  if(!in || !in->Read(count) || count == 0 || count > MaxEntries)
    RETURN_ERROR_RESULT(ResultCode::FileCorrupted, "Invalid Metal trace member count");
  bytebuf buffer;
  buffer.resize(CopyBufferSize);
  std::set<std::string> files;
  std::map<std::string, std::string> aliases;
  for(uint32_t i = 0; i < count; i++)
  {
    uint32_t length = 0;
    if(!in->Read(length) || length == 0 || length >= MaxPathBytes)
      RETURN_ERROR_RESULT(ResultCode::FileCorrupted, "Invalid Metal trace member name length");
    std::string name(length, '\0');
    uint64_t size = 0;
    if(!in->Read(&name[0], length) || !ValidMember(name) || !in->Read(size))
      RETURN_ERROR_RESULT(ResultCode::FileCorrupted, "Invalid Metal trace member header");

    // The caller owns this new private directory. We only create ordinary files and
    // directories; reject duplicate names, including aliases on case-insensitive volumes.
    const fs::path path = root / name;
    if(size == FileAliasEntry)
    {
      if(!in->Read(length) || length == 0 || length >= MaxPathBytes)
        RETURN_ERROR_RESULT(ResultCode::FileCorrupted, "Invalid Metal trace alias length");
      std::string target(length, '\0');
      if(!in->Read(&target[0], length) || !ValidMember(target) ||
         !aliases.emplace(name, target).second)
        RETURN_ERROR_RESULT(ResultCode::FileCorrupted, "Invalid Metal trace alias");
      continue;
    }
    if(size == DirectoryEntry)
    {
      if(!fs::create_directory(path, ec) || ec)
        RETURN_ERROR_RESULT(ResultCode::FileCorrupted, "Invalid Metal trace directory %s", name.c_str());
      continue;
    }
    if(size > in->GetSize() - in->GetOffset())
      RETURN_ERROR_RESULT(ResultCode::FileCorrupted, "Truncated Metal trace member %s", name.c_str());
    std::unique_ptr<FILE, decltype(&fclose)> file(fopen(path.c_str(), "wbx"), fclose);
    if(!file)
      RETURN_ERROR_RESULT(ResultCode::FileIOFailed, "Cannot extract Metal trace member %s", name.c_str());
    for(uint64_t left = size; left > 0;)
    {
      const size_t amount = size_t(RDCMIN<uint64_t>(left, buffer.size()));
      if(!in->Read(buffer.data(), amount) || fwrite(buffer.data(), 1, amount, file.get()) != amount)
        RETURN_ERROR_RESULT(ResultCode::FileIOFailed, "Cannot restore Metal trace member %s", name.c_str());
      left -= amount;
    }
    if(fclose(file.release()) != 0)
      RETURN_ERROR_RESULT(ResultCode::FileIOFailed, "Cannot finish Metal trace member %s", name.c_str());
    files.insert(name);
  }
  for(const auto &alias : aliases)
  {
    if(files.count(alias.second) == 0)
      RETURN_ERROR_RESULT(ResultCode::FileCorrupted, "Missing Metal trace alias target");
    fs::create_hard_link(root / alias.second, root / alias.first, ec);
    if(ec)
      RETURN_ERROR_RESULT(ResultCode::FileIOFailed, "Cannot restore Metal trace alias %s",
                          alias.first.c_str());
  }
  if(!in->AtEnd() || in->IsErrored())
    RETURN_ERROR_RESULT(ResultCode::FileCorrupted, "Invalid end of the embedded Metal trace");
  return ResultCode::Succeeded;
}
