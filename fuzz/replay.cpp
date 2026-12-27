// Copyright 2026 Math/Physics Academy
// SPDX-License-Identifier: Apache-2.0

// The fuzz targets without libFuzzer: each file named, or each file in each
// folder named, is given to the target once. Every build replays the
// corpus this way, so a fault once found and fixed stays fixed.

import std;

extern "C" int LLVMFuzzerTestOneInput(const std::uint8_t* data, std::size_t size);

namespace
{

int run(const std::filesystem::path& file)
{
  std::ifstream in{file, std::ios::binary};
  const std::string bytes{std::istreambuf_iterator<char>{in}, {}};
  (void)LLVMFuzzerTestOneInput(reinterpret_cast<const std::uint8_t*>(bytes.data()), bytes.size());
  return 1;
}

} // namespace

int main(int argc, char** argv)
{
  int inputs = 0;
  for (int i = 1; i < argc; ++i)
  {
    const std::filesystem::path p{argv[i]};
    if (std::filesystem::is_directory(p))
    {
      std::vector<std::filesystem::path> files;
      for (const auto& e : std::filesystem::recursive_directory_iterator(p))
        if (e.is_regular_file())
          files.push_back(e.path());
      std::ranges::sort(files);
      for (const auto& f : files)
        inputs += run(f);
    }
    else
    {
      inputs += run(p);
    }
  }
  std::println("{} inputs replayed", inputs);
  return inputs > 0 ? 0 : 1;
}
