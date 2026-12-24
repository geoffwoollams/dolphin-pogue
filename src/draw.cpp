#include "draw.h"

#include "core.h"

#include "VideoCommon/AbstractGfx.h"
#include "VideoCommon/AbstractPipeline.h"
#include "VideoCommon/AbstractShader.h"
#include "VideoCommon/AbstractTexture.h"
#include "VideoCommon/FramebufferShaderGen.h"
#include "VideoCommon/NativeVertexFormat.h"
#include "VideoCommon/Present.h"
#include "VideoCommon/RenderState.h"
#include "VideoCommon/VertexManagerBase.h"

#include <imgui.h>

#include <SDL3/SDL_timer.h>

#include <atomic>
#include <cmath>
#include <cstring>
#include <map>
#include <mutex>

namespace pogue {

namespace {

constexpr int LOADING = POGUE_OVERLAY_LAYER_COUNT, PICTURES = LOADING + 1; // the ring is drawn first

struct Picture
{
  bool shown = false, changed = false; // changed: its pixels, since the last upload
  int x = 0, y = 0, width = 0, height = 0;
  int pixel_width = 0, pixel_height = 0;
  uint32_t generation = 0;
  float opacity = 1;
  std::vector<uint32_t> pixels; // premultiplied 0xAARRGGBB
};

std::mutex s_lock;
Picture s_pictures[PICTURES]; // with s_lock

std::atomic<int> s_width{1280}, s_height{720}, s_top{0};
std::atomic<bool> s_resized{false}, s_redraw{false}, s_surface{false};
std::atomic<uint64_t> s_shown_at{0};
std::atomic<int> s_left_edge{0}, s_top_edge{0}, s_right_edge{1}, s_bottom_edge{1};

std::mutex s_written_lock;
std::map<std::string, bool> s_written;

// For the core's drawing thread only
struct Graphics
{
  std::unique_ptr<NativeVertexFormat> format;
  std::unique_ptr<AbstractPipeline> pipeline;
  std::unique_ptr<AbstractTexture> textures[PICTURES];
  bool failed = false;
};
Graphics s_graphics;

bool MakePipeline()
{
  if (s_graphics.pipeline) return true;
  if (s_graphics.failed) return false;
  s_graphics.failed = true;
  PortableVertexDeclaration declaration = {};
  declaration.position = {ComponentFormat::Float, 2, offsetof(ImDrawVert, pos), true, false};
  declaration.texcoords[0] = {ComponentFormat::Float, 2, offsetof(ImDrawVert, uv), true, false};
  declaration.colors[0] = {ComponentFormat::UByte, 4, offsetof(ImDrawVert, col), true, false};
  declaration.stride = sizeof(ImDrawVert);
  s_graphics.format = g_gfx->CreateNativeVertexFormat(declaration);
  const auto vertex = g_gfx->CreateShaderFromSource(ShaderStage::Vertex, FramebufferShaderGen::GenerateImGuiVertexShader(), nullptr, "menu vertex shader");
  const auto pixel = g_gfx->CreateShaderFromSource(ShaderStage::Pixel, FramebufferShaderGen::GenerateImGuiPixelShader(false), nullptr, "menu pixel shader");
  if (!s_graphics.format || !vertex || !pixel) return false;
  AbstractPipelineConfig config = {};
  config.vertex_format = s_graphics.format.get();
  config.vertex_shader = vertex.get();
  config.pixel_shader = pixel.get();
  config.rasterization_state = RenderState::GetNoCullRasterizationState(PrimitiveType::Triangles);
  config.depth_state = RenderState::GetNoDepthTestingDepthState();
  config.blending_state = RenderState::GetNoBlendingBlendState();
  config.blending_state.blend_enable = true;
  config.blending_state.src_factor = SrcBlendFactor::One;
  config.blending_state.dst_factor = DstBlendFactor::InvSrcAlpha;
  config.blending_state.src_factor_alpha = SrcBlendFactor::Zero;
  config.blending_state.dst_factor_alpha = DstBlendFactor::One;
  config.framebuffer_state.color_texture_format = g_presenter->GetBackbufferFormat();
  config.framebuffer_state.depth_texture_format = AbstractTextureFormat::Undefined;
  config.framebuffer_state.samples = 1;
  config.usage = AbstractPipelineUsage::Utility;
  s_graphics.pipeline = g_gfx->CreatePipeline(config);
  s_graphics.failed = !s_graphics.pipeline;
  if (s_graphics.failed) Log("error the menu can't be drawn");
  return !s_graphics.failed;
}

AbstractTexture* Upload(int id, Picture& picture)
{
  std::unique_ptr<AbstractTexture>& texture = s_graphics.textures[id];
  const uint32_t width = uint32_t(picture.pixel_width), height = uint32_t(picture.pixel_height);
  if (!texture || texture->GetWidth() != width || texture->GetHeight() != height)
  {
    texture = g_gfx->CreateTexture(TextureConfig(width, height, 1, 1, 1, AbstractTextureFormat::BGRA8, 0, AbstractTextureType::Texture_2DArray), "menu");
    picture.changed = true;
  }
  if (texture && std::exchange(picture.changed, false))
    texture->Load(0, width, height, width, reinterpret_cast<const uint8_t*>(picture.pixels.data()), picture.pixels.size() * 4);
  return texture.get();
}

// A ring of dots; returns whether it has turned
bool TurnRing(Picture& picture)
{
  constexpr int SIZE = 96, DOTS = 10;
  static uint64_t turn = ~0ull;
  const uint64_t now = SDL_GetTicks() / 90;
  if (now == turn && !picture.pixels.empty()) return false;
  turn = now;
  picture.pixels.resize(SIZE * SIZE);
  picture.pixel_width = picture.pixel_height = SIZE;
  picture.changed = true;
  for (int y = 0; y < SIZE; ++y) for (int x = 0; x < SIZE; ++x)
  {
    float light = 0, shade = 0;
    for (int dot = 0; dot < DOTS; ++dot)
    {
      const float angle = float(dot) * 6.2831853f / DOTS;
      const float away = std::hypot(float(x) + 0.5f - SIZE / 2.0f - 33 * std::cos(angle), float(y) + 0.5f - SIZE / 2.0f - 33 * std::sin(angle));
      const float bright = 0.2f + 0.8f * float((dot + DOTS - int(now % DOTS)) % DOTS) / (DOTS - 1);
      light = std::max(light, std::clamp(6.5f - away, 0.0f, 1.0f) * bright);
      shade = std::max(shade, std::clamp((10.0f - away) / 4, 0.0f, 1.0f) * 0.5f);
    }
    const uint32_t white = uint32_t(light * 255), cover = uint32_t((light + shade * (1 - light)) * 255);
    picture.pixels[size_t(y * SIZE + x)] = white * 0x010101u | cover << 24;
  }
  return true;
}

} // namespace

// ---- what the core asks (core.h)

void WindowSize(int* width, int* height) { *width = s_width, *height = s_height; }
int Top() { return s_top; }
bool Resized() { return s_resized.exchange(false); }

void SurfaceMade() { s_surface = true; }
bool WantsRedraw() { return s_redraw.exchange(false); }

void DrawOver(int width, int height)
{
  s_shown_at = SDL_GetTicks();
  const MathUtil::Rectangle<int>& game = g_presenter->GetTargetRectangle();
  s_left_edge = game.left, s_top_edge = game.top, s_right_edge = game.right, s_bottom_edge = game.bottom;
  if (!MakePipeline()) return;

  std::lock_guard lock(s_lock);
  std::vector<ImDrawVert> vertices;
  std::vector<AbstractTexture*> textures;
  for (const int id : {LOADING, int(POGUE_OVERLAY_LAYER_TINT), int(POGUE_OVERLAY_LAYER_PANEL), int(POGUE_OVERLAY_LAYER_BAR)})
  {
    Picture& picture = s_pictures[id];
    if (!picture.shown || picture.pixels.empty()) continue;
    AbstractTexture* texture = Upload(id, picture);
    if (!texture) continue;
    const uint32_t color = uint32_t(std::clamp(picture.opacity, 0.0f, 1.0f) * 255 + 0.5f) * 0x01010101u;
    const float left = float(picture.x), top = float(picture.y), right = left + float(picture.width), bottom = top + float(picture.height);
    vertices.push_back({{left, top}, {0, 0}, color});
    vertices.push_back({{right, top}, {1, 0}, color});
    vertices.push_back({{left, bottom}, {0, 1}, color});
    vertices.push_back({{right, bottom}, {1, 1}, color});
    textures.push_back(texture);
  }
  if (textures.empty()) return;

  std::vector<uint16_t> indices;
  for (size_t i = 0; i < textures.size(); ++i)
    for (const int corner : {0, 1, 2, 2, 1, 3}) indices.push_back(uint16_t(i * 4 + size_t(corner)));
  const float uniforms[4] = {2.0f / float(width), 2.0f / float(height), 0, 0};
  g_gfx->SetViewport(0, 0, float(width), float(height), 0, 1);
  g_gfx->SetPipeline(s_graphics.pipeline.get());
  g_gfx->SetSamplerState(0, RenderState::GetLinearSamplerState());
  g_vertex_manager->UploadUtilityUniforms(uniforms, sizeof uniforms);
  uint32_t first_vertex, first_index;
  g_vertex_manager->UploadUtilityVertices(vertices.data(), sizeof(ImDrawVert), uint32_t(vertices.size()), indices.data(), uint32_t(indices.size()),
                                          &first_vertex, &first_index);
  g_gfx->SetScissorRect(g_gfx->ConvertFramebufferRectangle(MathUtil::Rectangle<int>(0, 0, width, height), g_gfx->GetCurrentFramebuffer()));
  for (size_t i = 0; i < textures.size(); ++i)
  {
    g_gfx->SetTexture(0, textures[i]);
    g_gfx->DrawIndexed(first_index + uint32_t(i) * 6, 6, first_vertex);
  }
}

void EndDrawing() { s_graphics = {}; }

void PictureWritten(const std::string& path, bool worked)
{
  std::lock_guard lock(s_written_lock);
  s_written[path] = worked;
}

// ---- what the window's thread asks

namespace draw {

void SetWindow(int width, int height, int top)
{
  if (width == s_width && height == s_height && top == s_top) return;
  s_width = width, s_height = height, s_top = top;
  s_resized = true;
  AskForRedraw();
}

bool Show(PogueOverlay* overlay, bool loading)
{
  PogueOverlayLayer layers[POGUE_OVERLAY_LAYER_COUNT];
  const int count = pogue_overlay_layers(overlay, layers);
  bool different = false;
  std::lock_guard lock(s_lock);
  bool shown[PICTURES] = {};
  for (int i = 0; i < count; ++i)
  {
    const PogueOverlayLayer& from = layers[i];
    struct Picture& to = s_pictures[from.id];
    shown[from.id] = true;
    const size_t size = size_t(from.pixel_width) * size_t(from.pixel_height);
    if (to.generation != from.generation || to.pixels.size() != size)
    {
      to.generation = from.generation;
      to.pixel_width = from.pixel_width, to.pixel_height = from.pixel_height;
      to.pixels.assign(from.pixels, from.pixels + size);
      to.changed = different = true;
    }
    else if (from.changed_width > 0 && from.changed_height > 0)
    {
      for (int y = from.changed_y; y < from.changed_y + from.changed_height; ++y)
      {
        const size_t at = size_t(y) * size_t(from.pixel_width) + size_t(from.changed_x);
        std::memcpy(&to.pixels[at], from.pixels + at, size_t(from.changed_width) * 4);
      }
      to.changed = different = true;
    }
    different |= to.x != from.x || to.y != from.y || to.width != from.width || to.height != from.height || to.opacity != from.opacity;
    to.x = from.x, to.y = from.y, to.width = from.width, to.height = from.height, to.opacity = from.opacity;
  }
  if (loading)
  {
    struct Picture& ring = s_pictures[LOADING];
    shown[LOADING] = true;
    different |= TurnRing(ring);
    int left, top, width, height;
    pogue_overlay_picture_rect(overlay, &left, &top, &width, &height);
    ring.width = ring.height = std::max(48, height / 12);
    ring.x = left + (width - ring.width) / 2, ring.y = top + (height - ring.height) / 2;
  }
  for (int id = 0; id < PICTURES; ++id) different |= std::exchange(s_pictures[id].shown, shown[id]) != shown[id];
  return different;
}

bool HasSurface() { return s_surface; }

void AskForRedraw() { s_redraw = true; }

int64_t Idle() { return int64_t(SDL_GetTicks()) - int64_t(s_shown_at.load()); }

Rect Picture() { return {s_left_edge, s_top_edge, s_right_edge, s_bottom_edge}; }

std::optional<bool> PictureDone(const std::string& path)
{
  std::lock_guard lock(s_written_lock);
  const auto it = s_written.find(path);
  if (it == s_written.end()) return {};
  const bool worked = it->second;
  s_written.erase(it);
  return worked;
}

} // namespace draw
} // namespace pogue
