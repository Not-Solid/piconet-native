#pragma once
// THE RENDERER's OWN GPU TYPES (render1-vk17, "delete Dawn"): the plain data the renderer keeps about what it draws (formats,
// extents, the targets' load and store, a pipeline's fixed state as data, samplers, texture groups) and IDENTITY HANDLES for its
// objects (textures, views, samplers, groups). There is no device behind them: a handle is a shared identity whose Get() is a
// unique pointer, the key the Vulkan backend's mirrors (lib/vk: textures, targets, samplers, groups) hold each object's Vulkan
// side by. Written for this renderer alone: only what it uses.
#include <cstdint>
#include <memory>
#include <type_traits>
#include <vector>

namespace gpu {
#define GPU_FLAGS(T)                                                                                                              \
  inline constexpr T operator|(T a, T b) noexcept { return static_cast<T>(static_cast<uint32_t>(a) | static_cast<uint32_t>(b)); } \
  inline constexpr T operator&(T a, T b) noexcept { return static_cast<T>(static_cast<uint32_t>(a) & static_cast<uint32_t>(b)); } \
  inline constexpr T& operator|=(T& a, T b) noexcept { return a = a | b; }                                                        \
  inline constexpr bool operator!(T a) noexcept { return static_cast<uint32_t>(a) == 0; }

enum class TextureFormat : uint32_t {
  Undefined,
  R8Unorm, RG8Unorm, RGBA8Unorm, RGBA8UnormSrgb, BGRA8Unorm, BGRA8UnormSrgb, RGB10A2Unorm,
  R16Float, RG16Float, RGBA16Float, R16Sint, RG16Uint, RGBA16Uint,
  R32Float, RG32Float, RGBA32Float, R32Uint, RG32Uint, RGBA32Uint,
  Depth16Unorm, Depth24Plus, Depth24PlusStencil8, Depth32Float, Depth32FloatStencil8, Stencil8,
  BC1RGBAUnorm, BC1RGBAUnormSrgb, BC2RGBAUnorm, BC2RGBAUnormSrgb, BC3RGBAUnorm, BC3RGBAUnormSrgb, BC4RUnorm, BC4RSnorm,
  BC5RGUnorm, BC5RGSnorm, BC6HRGBUfloat, BC6HRGBFloat, BC7RGBAUnorm, BC7RGBAUnormSrgb,
  // (ASTC: read from texture packs as data; the Vulkan device here takes none: g_astcTexturesSupported)
  ASTC4x4Unorm, ASTC4x4UnormSrgb, ASTC5x4Unorm, ASTC5x4UnormSrgb, ASTC5x5Unorm, ASTC5x5UnormSrgb, ASTC6x5Unorm, ASTC6x5UnormSrgb, ASTC6x6Unorm, ASTC6x6UnormSrgb, ASTC8x5Unorm, ASTC8x5UnormSrgb, ASTC8x6Unorm, ASTC8x6UnormSrgb, ASTC8x8Unorm, ASTC8x8UnormSrgb, ASTC10x5Unorm, ASTC10x5UnormSrgb, ASTC10x6Unorm, ASTC10x6UnormSrgb, ASTC10x8Unorm, ASTC10x8UnormSrgb, ASTC10x10Unorm, ASTC10x10UnormSrgb, ASTC12x10Unorm, ASTC12x10UnormSrgb, ASTC12x12Unorm, ASTC12x12UnormSrgb,
};
enum class TextureUsage : uint32_t { None = 0, CopySrc = 1, CopyDst = 2, TextureBinding = 4, StorageBinding = 8, RenderAttachment = 16 };
GPU_FLAGS(TextureUsage)
enum class TextureDimension : uint32_t { e1D, e2D, e3D };
enum class TextureViewDimension : uint32_t { Undefined, e2D, e2DArray };
enum class TextureAspect : uint32_t { All, DepthOnly, StencilOnly };
enum class ComponentSwizzle : uint32_t { Undefined, Zero, One, R, G, B, A };
enum class AddressMode : uint32_t { ClampToEdge, Repeat, MirrorRepeat };
enum class FilterMode : uint32_t { Nearest, Linear };
enum class MipmapFilterMode : uint32_t { Undefined, Nearest, Linear };
enum class CompareFunction : uint32_t { Undefined, Never, Less, Equal, LessEqual, Greater, NotEqual, GreaterEqual, Always };
enum class BlendFactor : uint32_t {
  Zero, One, Src, OneMinusSrc, SrcAlpha, OneMinusSrcAlpha, Dst, OneMinusDst, DstAlpha, OneMinusDstAlpha, SrcAlphaSaturated,
  Constant, OneMinusConstant, Src1, OneMinusSrc1, Src1Alpha, OneMinusSrc1Alpha,
};
enum class BlendOperation : uint32_t { Add, Subtract, ReverseSubtract, Min, Max };
enum class ColorWriteMask : uint32_t { None = 0, Red = 1, Green = 2, Blue = 4, Alpha = 8, All = 15 };
GPU_FLAGS(ColorWriteMask)
enum class LoadOp : uint32_t { Undefined, Load, Clear };
enum class StoreOp : uint32_t { Undefined, Store, Discard };
enum class PrimitiveTopology : uint32_t { PointList, LineList, LineStrip, TriangleList, TriangleStrip };
enum class IndexFormat : uint32_t { Undefined, Uint16, Uint32 };
enum class CullMode : uint32_t { None, Front, Back };
enum class FrontFace : uint32_t { CCW, CW };
enum class StencilOperation : uint32_t { Keep, Zero, Replace, IncrementClamp };
enum class OptionalBool : uint32_t { False, True, Undefined };
enum class VertexStepMode : uint32_t { Vertex, Instance };
enum class VertexFormat : uint32_t {
  Uint8x2, Uint8x4, Sint8x2, Sint8x4, Unorm8x2, Unorm8x4, Snorm8x2, Snorm8x4,
  Uint16x2, Uint16x4, Sint16x2, Sint16x4, Unorm16x2, Unorm16x4, Snorm16x2, Snorm16x4, Float16x2, Float16x4,
  Float32, Float32x2, Float32x3, Float32x4, Uint32, Uint32x2, Uint32x3, Uint32x4, Sint32, Sint32x2, Sint32x3, Sint32x4,
};
enum class ShaderStage : uint32_t { None = 0, Vertex = 1, Fragment = 2, Compute = 4 };
GPU_FLAGS(ShaderStage)
enum class BufferBindingType : uint32_t { Undefined, Uniform, Storage, ReadOnlyStorage };
enum class SamplerBindingType : uint32_t { Undefined, Filtering, NonFiltering, Comparison };
enum class TextureSampleType : uint32_t { Undefined, Float, UnfilterableFloat, Depth, Sint, Uint };
#undef GPU_FLAGS

struct Extent3D {
  uint32_t width = 0, height = 1, depthOrArrayLayers = 1;
  bool operator==(const Extent3D&) const = default;
};
struct Origin3D {
  uint32_t x = 0, y = 0, z = 0;
};
struct Color {
  double r = 0, g = 0, b = 0, a = 0;
};

// ---- identity handles: what the renderer made, named; no device behind them ----
template <class Info>
class Handle {
public:
  Handle() noexcept = default;
  explicit Handle(std::shared_ptr<const Info> info) noexcept : m_info(std::move(info)) {}
  const void* Get() const noexcept { return m_info.get(); }
  explicit operator bool() const noexcept { return m_info != nullptr; }
  bool operator==(const Handle& o) const noexcept { return m_info == o.m_info; }
  const Info* info() const noexcept { return m_info.get(); }

protected:
  std::shared_ptr<const Info> m_info;
};

struct TextureDescriptor {
  const char* label = nullptr;
  TextureUsage usage = TextureUsage::None;
  TextureDimension dimension = TextureDimension::e2D;
  Extent3D size;
  TextureFormat format = TextureFormat::Undefined;
  uint32_t mipLevelCount = 1;
  uint32_t sampleCount = 1;
};
struct TextureComponentSwizzle {
  ComponentSwizzle r = ComponentSwizzle::Undefined, g = ComponentSwizzle::Undefined, b = ComponentSwizzle::Undefined,
                   a = ComponentSwizzle::Undefined;
};
struct TextureComponentSwizzleDescriptor {
  TextureComponentSwizzle swizzle;
};
struct TextureViewDescriptor {
  const char* label = nullptr;
  TextureFormat format = TextureFormat::Undefined;
  TextureViewDimension dimension = TextureViewDimension::Undefined;
  uint32_t baseMipLevel = 0, mipLevelCount = UINT32_MAX, baseArrayLayer = 0, arrayLayerCount = UINT32_MAX;
  TextureAspect aspect = TextureAspect::All;
  TextureComponentSwizzle swizzle;
};
struct TextureInfo {
  TextureDescriptor desc;
};
class TextureView;
class Texture : public Handle<TextureInfo> {
public:
  using Handle::Handle;
  uint32_t GetWidth() const noexcept { return m_info ? m_info->desc.size.width : 0; }
  uint32_t GetHeight() const noexcept { return m_info ? m_info->desc.size.height : 0; }
  uint32_t GetDepthOrArrayLayers() const noexcept { return m_info ? m_info->desc.size.depthOrArrayLayers : 0; }
  uint32_t GetMipLevelCount() const noexcept { return m_info ? m_info->desc.mipLevelCount : 0; }
  uint32_t GetSampleCount() const noexcept { return m_info ? m_info->desc.sampleCount : 0; }
  TextureFormat GetFormat() const noexcept { return m_info ? m_info->desc.format : TextureFormat::Undefined; }
  TextureUsage GetUsage() const noexcept { return m_info ? m_info->desc.usage : TextureUsage::None; }
  TextureView CreateView(const TextureViewDescriptor* d = nullptr) const;
};
struct TextureViewInfo {
  Texture texture;
  TextureViewDescriptor desc;
};
class TextureView : public Handle<TextureViewInfo> {
public:
  using Handle::Handle;
  const Texture& texture() const noexcept {
    static const Texture none;
    return m_info ? m_info->texture : none;
  }
};
inline Texture make_texture(const TextureDescriptor& d) {
  auto info = std::make_shared<TextureInfo>();
  info->desc = d;
  info->desc.label = nullptr;  // (not kept: the caller's string)
  return Texture{std::move(info)};
}
inline TextureView Texture::CreateView(const TextureViewDescriptor* d) const {
  auto info = std::make_shared<TextureViewInfo>();
  info->texture = *this;
  if (d != nullptr)
    info->desc = *d;
  info->desc.label = nullptr;
  return TextureView{std::move(info)};
}

// a texture region's place, and the layout of texels in host memory (the recorder's uploads and copies: frame_packet.hpp)
struct TexelCopyBufferLayout {
  uint64_t offset = 0;
  uint32_t bytesPerRow = 0, rowsPerImage = 0;
};
struct TexelCopyTextureInfo {
  Texture texture;
  uint32_t mipLevel = 0;
  Origin3D origin;
  TextureAspect aspect = TextureAspect::All;
};

struct SamplerDescriptor {
  const char* label = nullptr;
  AddressMode addressModeU = AddressMode::ClampToEdge, addressModeV = AddressMode::ClampToEdge, addressModeW = AddressMode::ClampToEdge;
  FilterMode magFilter = FilterMode::Nearest, minFilter = FilterMode::Nearest;
  MipmapFilterMode mipmapFilter = MipmapFilterMode::Nearest;
  float lodMinClamp = 0.f, lodMaxClamp = 32.f;
  CompareFunction compare = CompareFunction::Undefined;
  uint16_t maxAnisotropy = 1;
};
struct SamplerInfo {
  SamplerDescriptor desc;
};
class Sampler : public Handle<SamplerInfo> {
public:
  using Handle::Handle;
};
inline Sampler make_sampler(const SamplerDescriptor& d) {
  auto info = std::make_shared<SamplerInfo>();
  info->desc = d;
  info->desc.label = nullptr;
  return Sampler{std::move(info)};
}

// a texture group: what it binds, entry by entry (the Vulkan backend's texture groups: 8 x (view, sampler))
struct BindGroupEntry {
  uint32_t binding = 0;
  TextureView textureView;
  Sampler sampler;
};
struct BindGroupDescriptor {
  const char* label = nullptr;
  size_t entryCount = 0;
  const BindGroupEntry* entries = nullptr;
};
// a group holds what it binds alive (its entries' handles), so a view's identity is not reused while a group names it
struct BindGroupInfo {
  std::vector<BindGroupEntry> entries;
};
class BindGroup : public Handle<BindGroupInfo> {
public:
  using Handle::Handle;
};
inline BindGroup make_bind_group(const BindGroupDescriptor& d) {
  auto info = std::make_shared<BindGroupInfo>();
  info->entries.assign(d.entries, d.entries + d.entryCount);
  return BindGroup{std::move(info)};
}

// ---- a pipeline's fixed state, as data (the Vulkan backend's recipe reads it: lib/vk/pipelines.cpp tell_pipeline) ----
struct BlendComponent {
  BlendOperation operation = BlendOperation::Add;
  BlendFactor srcFactor = BlendFactor::One, dstFactor = BlendFactor::Zero;
};
struct BlendState {
  BlendComponent color, alpha;
};
struct ColorTargetState {
  TextureFormat format = TextureFormat::Undefined;
  const BlendState* blend = nullptr;
  ColorWriteMask writeMask = ColorWriteMask::All;
};
struct FragmentState {
  uint32_t targetCount = 0;
  const ColorTargetState* targets = nullptr;
};
struct VertexAttribute {
  VertexFormat format = VertexFormat::Float32;
  uint64_t offset = 0;
  uint32_t shaderLocation = 0;
};
struct VertexBufferLayout {
  VertexStepMode stepMode = VertexStepMode::Vertex;
  uint64_t arrayStride = 0;
  size_t attributeCount = 0;
  const VertexAttribute* attributes = nullptr;
};
struct VertexState {
  size_t bufferCount = 0;
  const VertexBufferLayout* buffers = nullptr;
};
struct PrimitiveState {
  PrimitiveTopology topology = PrimitiveTopology::TriangleList;
  IndexFormat stripIndexFormat = IndexFormat::Undefined;
  FrontFace frontFace = FrontFace::CCW;
  CullMode cullMode = CullMode::None;
};
struct StencilFaceState {
  CompareFunction compare = CompareFunction::Always;
  StencilOperation failOp = StencilOperation::Keep, depthFailOp = StencilOperation::Keep, passOp = StencilOperation::Keep;
};
struct DepthStencilState {
  TextureFormat format = TextureFormat::Undefined;
  OptionalBool depthWriteEnabled = OptionalBool::Undefined;
  CompareFunction depthCompare = CompareFunction::Undefined;
  StencilFaceState stencilFront, stencilBack;
  uint32_t stencilReadMask = 0xFFFFFFFF, stencilWriteMask = 0xFFFFFFFF;
  int32_t depthBias = 0;
  float depthBiasSlopeScale = 0.f, depthBiasClamp = 0.f;
};
struct MultisampleState {
  uint32_t count = 1;
  uint32_t mask = 0xFFFFFFFF;
  bool alphaToCoverageEnabled = false;
};
struct RenderPipelineDescriptor {
  const char* label = nullptr;
  VertexState vertex;
  PrimitiveState primitive;
  const DepthStencilState* depthStencil = nullptr;
  MultisampleState multisample;
  const FragmentState* fragment = nullptr;
};
} // namespace gpu
