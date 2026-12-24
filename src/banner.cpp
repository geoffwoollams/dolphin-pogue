#include "banner.h"

#include "Core/IOS/ES/Formats.h"
#include "VideoCommon/TextureDecoder.h"

#include <algorithm>
#include <cstring>

namespace pogue {

namespace {

using Bytes = std::vector<uint8_t>;
constexpr size_t MOST = 32 << 20;

struct Part
{
  const uint8_t* data = nullptr;
  size_t size = 0;
  bool Has(size_t at, size_t length) const { return at <= size && length <= size - at; }
  uint32_t Big32(size_t at) const { return Has(at, 4) ? uint32_t(data[at]) << 24 | uint32_t(data[at + 1]) << 16 | uint32_t(data[at + 2]) << 8 | data[at + 3] : 0; }
  uint16_t Big16(size_t at) const { return Has(at, 2) ? uint16_t(data[at] << 8 | data[at + 1]) : 0; }
  Part From(size_t at, size_t length) const { return Has(at, length) ? Part{data + at, length} : Part{}; }
  Part From(size_t at) const { return at <= size ? Part{data + at, size - at} : Part{}; }
};

struct Entry { std::string name; Part data; };

// The files of a U8 archive, by name alone: the folders say nothing that is needed here
std::vector<Entry> Files(Part archive)
{
  std::vector<Entry> files;
  if (archive.Big32(0) != 0x55AA382D) return files;
  const size_t root = archive.Big32(4);
  const size_t count = archive.Big32(root + 8);
  if (count < 1 || count > 4096 || !archive.Has(root, count * 12)) return files;
  const size_t names = root + count * 12;
  for (size_t i = 1; i < count; ++i)
  {
    const size_t node = root + i * 12;
    if (archive.data[node]) continue; // a folder
    std::string name;
    for (size_t at = names + (archive.Big32(node) & 0xFFFFFF); at < archive.size && archive.data[at] && name.size() < 256; ++at) name += char(archive.data[at]);
    files.push_back({name, archive.From(archive.Big32(node + 4), archive.Big32(node + 8))});
  }
  return files;
}

// LZ77 as the console has it, "LZ77" and its header before it or only the header; what isn't packed comes back as it is
Bytes Unpack(Part in)
{
  if (in.Has(0, 4) && !std::memcmp(in.data, "LZ77", 4)) in = in.From(4);
  else if (in.Big32(0) == 0x55AA382D) return Bytes(in.data, in.data + in.size);
  Bytes out;
  if (!in.Has(0, 4) || in.data[0] != 0x10) return out;
  const size_t size = size_t(in.data[1]) | size_t(in.data[2]) << 8 | size_t(in.data[3]) << 16;
  if (size > MOST) return out;
  out.reserve(size);
  for (size_t at = 4; at < in.size && out.size() < size;)
  {
    const uint8_t flags = in.data[at++];
    for (int bit = 7; bit >= 0 && out.size() < size; --bit)
    {
      if (!(flags >> bit & 1))
      {
        if (at >= in.size) return {};
        out.push_back(in.data[at++]);
        continue;
      }
      const uint16_t code = in.Big16(at);
      if (!in.Has(at, 2)) return {};
      at += 2;
      const size_t back = size_t(code & 0xFFF) + 1;
      if (back > out.size()) return {};
      for (int left = (code >> 12) + 3; left && out.size() < size; --left) out.push_back(out[out.size() - back]);
    }
  }
  return out.size() == size ? out : Bytes{};
}

// The first picture of a TPL file
Image ReadTexture(Part file)
{
  Image image;
  if (file.Big32(0) != 0x0020AF30 || !file.Big32(4)) return image;
  const size_t table = file.Big32(8);
  const size_t header = file.Big32(table), palette = file.Big32(table + 4);
  if (!file.Has(header, 12)) return image;
  const int height = file.Big16(header), width = file.Big16(header + 2);
  const uint32_t format = file.Big32(header + 4);
  if (width < 1 || height < 1 || width > 1024 || height > 1024) return image;
  if (format > 0xE || format == 7 || (format > 0xA && format != 0xE)) return image;
  const TextureFormat texture = TextureFormat(format);
  // It is decoded in whole blocks
  const int block_width = TexDecoder_GetBlockWidthInTexels(texture), block_height = TexDecoder_GetBlockHeightInTexels(texture);
  const int across = (width + block_width - 1) / block_width * block_width, down = (height + block_height - 1) / block_height * block_height;
  const Part pixels = file.From(file.Big32(header + 8), size_t(TexDecoder_GetTextureSizeInBytes(across, down, texture)));
  if (!pixels.data) return image;
  Bytes colors(size_t(TexDecoder_GetPaletteSize(texture)) + 64);
  TLUTFormat color_format = TLUTFormat::RGB5A3;
  if (format >= 8 && format <= 0xA)
  {
    const uint32_t kind = file.Big32(palette + 4);
    const Part from = file.From(file.Big32(palette + 8));
    if (!file.Has(palette, 12) || kind > 2 || !from.data) return image;
    color_format = TLUTFormat(kind);
    std::memcpy(colors.data(), from.data, std::min({from.size, colors.size(), size_t(file.Big16(palette)) * 2}));
  }
  // (the decoder may read a little further than the texture, and write past a row that isn't whole)
  Bytes source(pixels.size + 64);
  std::memcpy(source.data(), pixels.data, pixels.size);
  std::vector<uint32_t> decoded(size_t(across) * size_t(down) + 16);
  TexDecoder_Decode(reinterpret_cast<uint8_t*>(decoded.data()), source.data(), across, down, texture, colors.data(), color_format);
  image.width = width, image.height = height;
  for (int y = 0; y < height; ++y)
    for (int x = 0; x < width; ++x)
    {
      const uint32_t c = decoded[size_t(y) * size_t(across) + size_t(x)]; // red first in memory
      image.pixels.push_back((c & 0xFF00FF00) | (c >> 16 & 0xFF) | (c & 0xFF) << 16);
    }
  return image;
}

// How much of it can be seen and isn't one colour: the game's logo rather than a shadow or a background
double Worth(const Image& image)
{
  if (image.width < 24 || image.height < 24) return 0;
  double seen = 0, changes = 0;
  for (int y = 1; y < image.height; ++y)
    for (int x = 1; x < image.width; ++x)
    {
      const uint32_t c = image.pixels[size_t(y * image.width + x)], left = image.pixels[size_t(y * image.width + x - 1)];
      if (c >> 24 < 64) continue;
      ++seen;
      const auto part = [&](int shift) { return std::abs(int(c >> shift & 0xFF) - int(left >> shift & 0xFF)); };
      if (part(0) + part(8) + part(16) > 24) ++changes;
    }
  return seen * std::min(1.0, 0.1 + changes / (seen + 1) * 4);
}

} // namespace

Image ReadWiiBanner(const std::vector<uint8_t>& file)
{
  Image best;
  double worth = 0;
  const Part all{file.data(), file.size()};
  size_t start = 0;
  while (start < std::min<size_t>(all.size, 0x1000) && all.Big32(start) != 0x55AA382D) start += 0x20;
  for (const char* wanted : {"icon.bin", "banner.bin"})
  {
    for (const Entry& entry : Files(all.From(start)))
    {
      if (entry.name != wanted) continue;
      const bool summed = entry.data.Has(0, 0x20) && !std::memcmp(entry.data.data, "IMD5", 4);
      const Bytes inside = Unpack(summed ? entry.data.From(0x20) : entry.data);
      for (const Entry& each : Files({inside.data(), inside.size()}))
      {
        if (each.name.size() < 4 || Lower(each.name.substr(each.name.size() - 4)) != ".tpl") continue;
        const Bytes texture = Unpack(each.data);
        Image image = ReadTexture(texture.empty() ? each.data : Part{texture.data(), texture.size()});
        if (const double now = Worth(image); now > worth) worth = now, best = std::move(image);
      }
    }
    if (!best.Empty()) break;
  }
  return best;
}

} // namespace pogue
