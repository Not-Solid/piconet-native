// vk_bench's device part (included by vk_bench.cpp): the shared device core (lib/vk/vk_core.inl) and the draw-cost pass.
#include "../../lib/vk/gpu_choice.hpp"  // (hotfix-071c: make_device's choice of GPU)
#include "../../lib/vk/requirements.hpp"  // (intel-1: the requirements' one list)
namespace {
#define VK_TAG "vk_bench"
#define VK_OUT stdout
#include "../../lib/vk/vk_core.inl"

// a vertex stage for the fill test: one triangle over the whole target, writing every input the fragment stage reads
std::string fill_vs(const std::string& frag, uint32_t bandRows = 0) {
  // (the fragment stage reads one block, "layout(location = 0) in FzrVary {...} vin;": the same block written out, each member set)
  std::string out = "#version 460\n", body;
  const size_t at = frag.find("layout(location = 0) in FzrVary {\n"), end = frag.find("} vin;\n", at);
  if (at != std::string::npos && end != std::string::npos) {
    const std::string block = frag.substr(at, end - at);
    out += "layout(location = 0) out FzrVary {\n" + block.substr(block.find('\n') + 1) + "} vout;\n";
    size_t l = block.find('\n') + 1;
    while (l < block.size()) {
      const size_t e = block.find(";\n", l);
      std::string line = block.substr(l, e - l);
      l = e + 2;
      line.erase(0, line.find_first_not_of(' '));
      if (line.rfind("flat ", 0) == 0)
        line.erase(0, 5);
      const size_t sp = line.find(' ');
      const std::string type = line.substr(0, sp), name = line.substr(sp + 1);
      std::string v;
      if (type == "float")
        v = "p.x";
      else if (type == "vec2")
        v = "p";
      else if (type == "vec3")
        v = "vec3(p, 0.5)";
      else if (type == "vec4")
        v = "vec4(p, 0.5, 1.0)";
      else if (type[0] == 'u')  // (render1-vk38: the instance as the game's vertex stage hands it, not a constant the link folds)
        v = type + "(uint(gl_InstanceIndex))";
      else
        v = type + "(0)";
      body += "  vout." + name + " = " + v + ";\n";
    }
  }
  if (bandRows != 0) {  // (render1-vk38: instance i a band of `bandRows` rows of the 1440: a wave holds several instances)
    out += fmt::format("void main() {{\n  const vec2 Q[6] = vec2[6](vec2(0.0), vec2(1.0, 0.0), vec2(0.0, 1.0), vec2(1.0, 0.0), vec2(1.0), vec2(0.0, 1.0));\n"
                       "  vec2 p = Q[gl_VertexIndex % 6];\n  float y = (float(gl_InstanceIndex) + p.y) * ({}.0 / 1440.0);\n"
                       "  gl_Position = vec4(p.x * 2.0 - 1.0, y * 2.0 - 1.0, 0.5, 1.0);\n", bandRows) + body + "}\n";
    return out;
  }
  out += "void main() {\n  vec2 p = vec2(float((gl_VertexIndex << 1) & 2), float(gl_VertexIndex & 2));\n"
         "  gl_Position = vec4(p * 2.0 - 1.0, 0.5, 1.0);\n" + body + "}\n";
  return out;
}

void draw_cost(const Dev& d, Keys& keys, const std::vector<SpvModule>& mods, VkPipelineCache cache) {
  constexpr uint32_t W = 2560, H = 1440, kDraws = 20, kRounds = 9;
  constexpr VkDeviceSize kBuf = 1 << 20;
  Buf vb = host_buffer(d, kBuf), ab = host_buffer(d, kBuf), rec = host_buffer(d, kBuf);
  std::memset(vb.p, 0, kBuf), std::memset(ab.p, 0, kBuf);
  Img color = image(d, kColor, W, H, VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT, VK_IMAGE_ASPECT_COLOR_BIT);
  Img depth = image(d, kDepth, W, H, VK_IMAGE_USAGE_DEPTH_STENCIL_ATTACHMENT_BIT, VK_IMAGE_ASPECT_DEPTH_BIT);
  std::vector<Img> maps;
  for (int i = 0; i < 8; ++i)
    maps.push_back(image(d, VK_FORMAT_R8G8B8A8_UNORM, 256, 256, VK_IMAGE_USAGE_SAMPLED_BIT | VK_IMAGE_USAGE_TRANSFER_DST_BIT, VK_IMAGE_ASPECT_COLOR_BIT));
  VkSamplerCreateInfo sci{VK_STRUCTURE_TYPE_SAMPLER_CREATE_INFO};
  sci.magFilter = sci.minFilter = VK_FILTER_LINEAR;
  sci.addressModeU = sci.addressModeV = sci.addressModeW = VK_SAMPLER_ADDRESS_MODE_REPEAT;
  sci.maxLod = 0.25f;
  VkSampler smp;
  VKCHECK(vkCreateSampler(d.dev, &sci, nullptr, &smp));
  VkDescriptorPoolSize ps[3] = {{VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, 3}, {VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE, 8}, {VK_DESCRIPTOR_TYPE_SAMPLER, 8}};
  VkDescriptorPoolCreateInfo pc{VK_STRUCTURE_TYPE_DESCRIPTOR_POOL_CREATE_INFO};
  pc.maxSets = 3, pc.poolSizeCount = 3, pc.pPoolSizes = ps;
  VkDescriptorPool pool;
  VKCHECK(vkCreateDescriptorPool(d.dev, &pc, nullptr, &pool));
  VkDescriptorSetAllocateInfo dai{VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO};
  dai.descriptorPool = pool, dai.descriptorSetCount = 3, dai.pSetLayouts = d.sets;
  VkDescriptorSet sets[3];
  VKCHECK(vkAllocateDescriptorSets(d.dev, &dai, sets));
  std::vector<VkWriteDescriptorSet> wr;
  const VkDescriptorBufferInfo bi[3] = {{vb.b, 0, VK_WHOLE_SIZE}, {ab.b, 0, VK_WHOLE_SIZE}, {rec.b, 0, VK_WHOLE_SIZE}};
  const auto w = [&](VkDescriptorSet s, uint32_t b, VkDescriptorType t, const VkDescriptorImageInfo* ii, const VkDescriptorBufferInfo* bb,
                     uint32_t n = 1) {
    VkWriteDescriptorSet x{VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET};
    x.dstSet = s, x.dstBinding = b, x.descriptorCount = n, x.descriptorType = t, x.pImageInfo = ii, x.pBufferInfo = bb;
    wr.push_back(x);
  };
  w(sets[0], 0, VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, nullptr, &bi[0]);
  w(sets[0], 1, VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, nullptr, &bi[1]);
  w(sets[1], 0, VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, nullptr, &bi[2]);
  VkDescriptorImageInfo ii[8], si[8];
  for (uint32_t i = 0; i < 8; ++i) {
    ii[i] = {VK_NULL_HANDLE, maps[i].v, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL};
    si[i] = {smp, VK_NULL_HANDLE, VK_IMAGE_LAYOUT_UNDEFINED};
  }
  w(sets[2], 0, VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE, ii, nullptr, 8);  // (render1-vk38: the maps' two arrays)
  w(sets[2], 1, VK_DESCRIPTOR_TYPE_SAMPLER, si, nullptr, 8);
  vkUpdateDescriptorSets(d.dev, static_cast<uint32_t>(wr.size()), wr.data(), 0, nullptr);
  VkCommandPoolCreateInfo cpc{VK_STRUCTURE_TYPE_COMMAND_POOL_CREATE_INFO};
  cpc.flags = VK_COMMAND_POOL_CREATE_RESET_COMMAND_BUFFER_BIT, cpc.queueFamilyIndex = d.qfam;
  VkCommandPool cpool;
  VKCHECK(vkCreateCommandPool(d.dev, &cpc, nullptr, &cpool));
  VkCommandBufferAllocateInfo cai{VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO};
  cai.commandPool = cpool, cai.level = VK_COMMAND_BUFFER_LEVEL_PRIMARY, cai.commandBufferCount = 1;
  VkCommandBuffer cb;
  VKCHECK(vkAllocateCommandBuffers(d.dev, &cai, &cb));
  VkFenceCreateInfo fci{VK_STRUCTURE_TYPE_FENCE_CREATE_INFO};
  VkFence fence;
  VKCHECK(vkCreateFence(d.dev, &fci, nullptr, &fence));
  const auto submit = [&] {
    VkSubmitInfo sub{VK_STRUCTURE_TYPE_SUBMIT_INFO};
    sub.commandBufferCount = 1, sub.pCommandBuffers = &cb;
    VKCHECK(vkQueueSubmit(d.queue, 1, &sub, fence));
    VKCHECK(vkWaitForFences(d.dev, 1, &fence, VK_TRUE, UINT64_MAX));
    VKCHECK(vkResetFences(d.dev, 1, &fence));
  };
  {  // the maps cleared to a colour; the targets to their layouts
    VkCommandBufferBeginInfo bb{VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO};
    VKCHECK(vkBeginCommandBuffer(cb, &bb));
    const VkClearColorValue cc{{0.6f, 0.4f, 0.8f, 0.7f}};
    const VkImageSubresourceRange rr{VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1};
    for (auto& m : maps) {
      barrier(cb, m.i, VK_IMAGE_ASPECT_COLOR_BIT, VK_IMAGE_LAYOUT_UNDEFINED, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL);
      vkCmdClearColorImage(cb, m.i, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, &cc, 1, &rr);
      barrier(cb, m.i, VK_IMAGE_ASPECT_COLOR_BIT, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL);
    }
    barrier(cb, color.i, VK_IMAGE_ASPECT_COLOR_BIT, VK_IMAGE_LAYOUT_UNDEFINED, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL);
    barrier(cb, depth.i, VK_IMAGE_ASPECT_DEPTH_BIT, VK_IMAGE_LAYOUT_UNDEFINED, VK_IMAGE_LAYOUT_DEPTH_ATTACHMENT_OPTIMAL);
    VKCHECK(vkEndCommandBuffer(cb));
    submit();
  }
  VkQueryPoolCreateInfo qpc{VK_STRUCTURE_TYPE_QUERY_POOL_CREATE_INFO};
  qpc.queryType = VK_QUERY_TYPE_TIMESTAMP, qpc.queryCount = 6;
  VkQueryPool qp;
  VKCHECK(vkCreateQueryPool(d.dev, &qpc, nullptr, &qp));
  // the texts: the first of 1, 4 and 8 TEV stages (the next count up where none has it, else the longest there is)
  for (uint32_t want : {1u, 4u, 8u}) {
    size_t ti = SIZE_MAX;
    for (uint32_t s = want; s <= 16 && ti == SIZE_MAX; ++s)
      for (size_t i = 0; i < keys.texts.size() && ti == SIZE_MAX; ++i)
        if (keys.texts[i].key.stages == s)
          ti = i;
    for (uint32_t s = want; s >= 1 && ti == SIZE_MAX; --s)  // (none so long: the longest there is)
      for (size_t i = 0; i < keys.texts.size() && ti == SIZE_MAX; ++i)
        if (keys.texts[i].key.stages == s)
          ti = i;
    if (ti == SIZE_MAX)
      continue;
    Text& t = keys.texts[ti];
    if (t.glsl.frag.empty())
      t.glsl = fzr::text::stages(t.text);
    // the record: 0.5 everywhere, the Program's words at the text's own place (its ub_prog: gen_u + N; the head's words 0)
    {
      auto* f = static_cast<float*>(rec.p);
      for (size_t i = 0; i < kBuf / 4; ++i)
        f[i] = 0.5f;
      const char* key = "uvec4 ub_prog(uint i) { uint k = gen_u + ";
      const size_t at = t.glsl.frag.find(key);
      if (at != std::string::npos) {
        const uint32_t n = static_cast<uint32_t>(std::strtoul(t.glsl.frag.c_str() + at + std::strlen(key), nullptr, 10));
        std::memcpy(static_cast<uint32_t*>(rec.p) + 4 * n, t.key.program.w, sizeof(t.key.program.w));
      } else {
        std::printf("vk_bench: DRAW text %zu: no ub_prog place found (the record is 0.5 everywhere)\n", ti);
      }
    }
    const Spirv vsw = compile_glsl(fill_vs(t.glsl.frag), true);
    if (!vsw.error.empty()) {
      std::fprintf(stderr, "vk_bench: the fill test's vertex stage: %s\n", vsw.error.c_str());
      continue;
    }
    VkShaderModule vsm = module_of(d, vsw.words), fsm = module_of(d, *mods[t.fs].words);
    double m0 = now_ms();
    VkPipeline libs[4] = {library(d, cache, VK_GRAPHICS_PIPELINE_LIBRARY_VERTEX_INPUT_INTERFACE_BIT_EXT, VK_NULL_HANDLE, true),
                          library(d, cache, VK_GRAPHICS_PIPELINE_LIBRARY_PRE_RASTERIZATION_SHADERS_BIT_EXT, vsm, true),
                          library(d, cache, VK_GRAPHICS_PIPELINE_LIBRARY_FRAGMENT_SHADER_BIT_EXT, fsm, true),
                          library(d, cache, VK_GRAPHICS_PIPELINE_LIBRARY_FRAGMENT_OUTPUT_INTERFACE_BIT_EXT, VK_NULL_HANDLE, true)};
    const double mLibs = now_ms() - m0;
    m0 = now_ms();
    VkPipeline fast = link(d, cache, libs, false);
    const double mFast = now_ms() - m0;
    m0 = now_ms();
    VkPipeline lto = link(d, cache, libs, true);
    const double mLto = now_ms() - m0;
    m0 = now_ms();
    VkPipeline mono = monolithic(d, cache, vsm, fsm);
    const double mMono = now_ms() - m0;
    std::vector<double> per[3];
    for (uint32_t r = 0; r < kRounds; ++r) {
      VkCommandBufferBeginInfo bb{VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO};
      VKCHECK(vkBeginCommandBuffer(cb, &bb));
      vkCmdResetQueryPool(cb, qp, 0, 6);
      VkRenderingAttachmentInfo ca{VK_STRUCTURE_TYPE_RENDERING_ATTACHMENT_INFO};
      ca.imageView = color.v, ca.imageLayout = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL, ca.loadOp = VK_ATTACHMENT_LOAD_OP_CLEAR;
      ca.storeOp = VK_ATTACHMENT_STORE_OP_STORE;
      VkRenderingAttachmentInfo da{VK_STRUCTURE_TYPE_RENDERING_ATTACHMENT_INFO};
      da.imageView = depth.v, da.imageLayout = VK_IMAGE_LAYOUT_DEPTH_ATTACHMENT_OPTIMAL, da.loadOp = VK_ATTACHMENT_LOAD_OP_CLEAR;
      da.storeOp = VK_ATTACHMENT_STORE_OP_STORE, da.clearValue.depthStencil = {1.0f, 0};
      VkRenderingInfo ri{VK_STRUCTURE_TYPE_RENDERING_INFO};
      ri.renderArea = {{0, 0}, {W, H}}, ri.layerCount = 1, ri.colorAttachmentCount = 1, ri.pColorAttachments = &ca, ri.pDepthAttachment = &da;
      const VkPipeline order[3] = {fast, lto, mono};
      for (uint32_t k = 0; k < 3; ++k) {
        const uint32_t which = (k + r) % 3;  // (interleaved: a b c, b c a, c a b, ...)
        vkCmdBeginRendering(cb, &ri);
        vkCmdBindPipeline(cb, VK_PIPELINE_BIND_POINT_GRAPHICS, order[which]);
        vkCmdBindDescriptorSets(cb, VK_PIPELINE_BIND_POINT_GRAPHICS, d.layout, 0, 3, sets, 0, nullptr);
        set_state(d, cb, W, H);
        vkCmdDraw(cb, 3, 1, 0, 0);  // (a warm draw, not timed)
        vkCmdWriteTimestamp(cb, VK_PIPELINE_STAGE_BOTTOM_OF_PIPE_BIT, qp, 2 * which);
        for (uint32_t n = 0; n < kDraws; ++n)
          vkCmdDraw(cb, 3, 1, 0, 0);
        vkCmdWriteTimestamp(cb, VK_PIPELINE_STAGE_BOTTOM_OF_PIPE_BIT, qp, 2 * which + 1);
        vkCmdEndRendering(cb);
      }
      VKCHECK(vkEndCommandBuffer(cb));
      submit();
      uint64_t ts[6];
      VKCHECK(vkGetQueryPoolResults(d.dev, qp, 0, 6, sizeof ts, ts, 8, VK_QUERY_RESULT_64_BIT | VK_QUERY_RESULT_WAIT_BIT));
      for (int k = 0; k < 3; ++k)
        per[k].push_back(static_cast<double>(ts[2 * k + 1] - ts[2 * k]) * d.props.limits.timestampPeriod / 1e6 / kDraws);
    }
    double med[3];
    for (int k = 0; k < 3; ++k) {
      std::sort(per[k].begin(), per[k].end());
      med[k] = per[k][per[k].size() / 2];
    }
    std::printf("vk_bench: DRAW text %zu (%u TEV stages): ms a full-screen draw at 2560x1440 (median of %u rounds of %u): fast-linked %.4f, "
                "link-time optimised %.4f, monolithic %.4f; made in: 4 libraries %.1f ms, fast link %.2f ms, LTO link %.1f ms, "
                "monolithic %.1f ms\n",
                ti, t.key.stages, kRounds, kDraws, med[0], med[1], med[2], mLibs, mFast, mLto, mMono);
    std::fflush(stdout);
    vkDeviceWaitIdle(d.dev);
    for (VkPipeline p : {fast, lto, mono, libs[0], libs[1], libs[2], libs[3]})
      vkDestroyPipeline(d.dev, p, nullptr);
    vkDestroyShaderModule(d.dev, vsm, nullptr);
    vkDestroyShaderModule(d.dev, fsm, nullptr);
  }
  vkDeviceWaitIdle(d.dev);  // (the pass's resources go with the process)
}

// ---- (render1-vk38) THE FORMS PASS (--forms): the fragment cost of representative texts as the generator writes them now, full
// screen and in bands of instances (a wave holding several), under two heads: the immediate route's (pairs, set 2) and the
// engine's TABLE head (the course's draws). Bindings read from the fragment text (sets.cpp's reading, with [N] arrays). The
// lane's comparison of the forms (today / texture arrays / the wave's record / both) was this pass at f72cea6.
struct FormBinding {
  uint32_t set, binding, count;
  VkDescriptorType type;
  bool array2d;  // (a texture2DArray)
  std::string name;
};
std::vector<FormBinding> form_bindings(const std::string& text) {
  std::vector<FormBinding> out;
  for (size_t at = text.find("layout(set = "); at != std::string::npos; at = text.find("layout(set = ", at + 1)) {
    const char* p = text.c_str() + at + std::strlen("layout(set = ");
    char* e = nullptr;
    FormBinding b{};
    b.set = static_cast<uint32_t>(std::strtoul(p, &e, 10));
    if (std::strncmp(e, ", binding = ", 12) != 0)
      continue;
    b.binding = static_cast<uint32_t>(std::strtoul(e + 12, &e, 10));
    b.count = 1;
    const char* eol = std::strchr(e, '\n');
    const std::string line(e, eol != nullptr ? static_cast<size_t>(eol - e) : std::strlen(e));
    if (line.rfind(", std430)", 0) == 0)
      b.type = VK_DESCRIPTOR_TYPE_STORAGE_BUFFER;
    else if (line.rfind(", std140)", 0) == 0)
      b.type = VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER;
    else if (line.rfind(") uniform texture", 0) == 0)
      b.type = VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE, b.array2d = line.find("texture2DArray") != std::string::npos;
    else if (line.rfind(") uniform sampler", 0) == 0)
      b.type = VK_DESCRIPTOR_TYPE_SAMPLER;
    else
      continue;
    if (const size_t lb = line.find('['); lb != std::string::npos && b.type != VK_DESCRIPTOR_TYPE_STORAGE_BUFFER)
      b.count = static_cast<uint32_t>(std::strtoul(line.c_str() + lb + 1, nullptr, 10));
    const size_t nb = line.find("B_");
    if (nb != std::string::npos)
      b.name = line.substr(nb, line.find(' ', nb) - nb);
    out.push_back(b);
  }
  return out;
}
void draw_forms(const Dev& d, Keys& keys, VkPipelineCache cache) {
  constexpr uint32_t W = 2560, H = 1440, kDraws = 20, kRounds = 9;
  constexpr VkDeviceSize kBuf = 1 << 20;
  Img color = image(d, kColor, W, H, VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT, VK_IMAGE_ASPECT_COLOR_BIT);
  std::vector<Img> maps;
  std::vector<VkImageView> arrViews;
  for (int i = 0; i < 8; ++i) {
    maps.push_back(image(d, VK_FORMAT_R8G8B8A8_UNORM, 256, 256, VK_IMAGE_USAGE_SAMPLED_BIT | VK_IMAGE_USAGE_TRANSFER_DST_BIT, VK_IMAGE_ASPECT_COLOR_BIT));
    VkImageViewCreateInfo vc{VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO};
    vc.image = maps.back().i, vc.viewType = VK_IMAGE_VIEW_TYPE_2D_ARRAY, vc.format = VK_FORMAT_R8G8B8A8_UNORM;
    vc.subresourceRange = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1};
    VkImageView v;
    VKCHECK(vkCreateImageView(d.dev, &vc, nullptr, &v));
    arrViews.push_back(v);
  }
  VkSamplerCreateInfo sci{VK_STRUCTURE_TYPE_SAMPLER_CREATE_INFO};
  sci.magFilter = sci.minFilter = VK_FILTER_LINEAR;
  sci.addressModeU = sci.addressModeV = sci.addressModeW = VK_SAMPLER_ADDRESS_MODE_REPEAT;
  sci.maxLod = 0.25f;
  VkSampler smp;
  VKCHECK(vkCreateSampler(d.dev, &sci, nullptr, &smp));
  VkCommandPoolCreateInfo cpc{VK_STRUCTURE_TYPE_COMMAND_POOL_CREATE_INFO};
  cpc.flags = VK_COMMAND_POOL_CREATE_RESET_COMMAND_BUFFER_BIT, cpc.queueFamilyIndex = d.qfam;
  VkCommandPool cpool;
  VKCHECK(vkCreateCommandPool(d.dev, &cpc, nullptr, &cpool));
  VkCommandBufferAllocateInfo cai{VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO};
  cai.commandPool = cpool, cai.level = VK_COMMAND_BUFFER_LEVEL_PRIMARY, cai.commandBufferCount = 1;
  VkCommandBuffer cb;
  VKCHECK(vkAllocateCommandBuffers(d.dev, &cai, &cb));
  VkFenceCreateInfo fci{VK_STRUCTURE_TYPE_FENCE_CREATE_INFO};
  VkFence fence;
  VKCHECK(vkCreateFence(d.dev, &fci, nullptr, &fence));
  const auto submit = [&] {
    VkSubmitInfo sub{VK_STRUCTURE_TYPE_SUBMIT_INFO};
    sub.commandBufferCount = 1, sub.pCommandBuffers = &cb;
    VKCHECK(vkQueueSubmit(d.queue, 1, &sub, fence));
    VKCHECK(vkWaitForFences(d.dev, 1, &fence, VK_TRUE, UINT64_MAX));
    VKCHECK(vkResetFences(d.dev, 1, &fence));
  };
  {
    VkCommandBufferBeginInfo bb{VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO};
    VKCHECK(vkBeginCommandBuffer(cb, &bb));
    const VkClearColorValue cc{{0.6f, 0.4f, 0.8f, 0.7f}};
    const VkImageSubresourceRange rr{VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1};
    for (auto& m : maps) {
      barrier(cb, m.i, VK_IMAGE_ASPECT_COLOR_BIT, VK_IMAGE_LAYOUT_UNDEFINED, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL);
      vkCmdClearColorImage(cb, m.i, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, &cc, 1, &rr);
      barrier(cb, m.i, VK_IMAGE_ASPECT_COLOR_BIT, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL);
    }
    barrier(cb, color.i, VK_IMAGE_ASPECT_COLOR_BIT, VK_IMAGE_LAYOUT_UNDEFINED, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL);
    VKCHECK(vkEndCommandBuffer(cb));
    submit();
  }
  VkQueryPoolCreateInfo qpc{VK_STRUCTURE_TYPE_QUERY_POOL_CREATE_INFO};
  qpc.queryType = VK_QUERY_TYPE_TIMESTAMP, qpc.queryCount = 8;
  VkQueryPool qp;
  VKCHECK(vkCreateQueryPool(d.dev, &qpc, nullptr, &qp));
  constexpr uint32_t kForms = 1;
  struct Want {
    uint32_t stages;
    bool ind;
  };
  const Want wants[] = {{1, false}, {3, false}, {5, false}, {6, false}, {8, false}, {1, true}, {3, true}, {5, true}};
  std::set<size_t> done;
  for (const Want w : wants) {
    size_t ti = SIZE_MAX;
    for (uint32_t s = w.stages; s >= 1 && ti == SIZE_MAX; --s)  // (the count asked, else the next fewer there is)
      for (size_t i = 0; i < keys.texts.size() && ti == SIZE_MAX; ++i) {
        const Text& t = keys.texts[i];
        if (t.key.stages != s || t.key.cls.lineMode != 0 || done.count(i) != 0)
          continue;
        const bool ind = t.text.find("fam_ind[") != std::string::npos;
        if (ind == w.ind)
          ti = i;
      }
    if (ti == SIZE_MAX)
      continue;
    done.insert(ti);
    Text& t = keys.texts[ti];
    const fzr::text::Shape sh = fzr::text::shape_of(t.key.program, t.key.cls);
    for (int head = 0; head < 2; ++head) {
      constexpr uint32_t kBands[3] = {0, 2, 8};
      struct One {
        VkPipeline p = VK_NULL_HANDLE, pb[3]{};
        VkPipelineLayout lay = VK_NULL_HANDLE;
        VkDescriptorSet sets[4]{};
        uint32_t nsets = 0;
        std::vector<Buf> bufs;
        uint32_t fsWords = 0;
      } one[4];
      VkDescriptorPool pool = VK_NULL_HANDLE;
      {
        VkDescriptorPoolSize ps[4] = {{VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, 64}, {VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER, 16},
                                      {VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE, 128}, {VK_DESCRIPTOR_TYPE_SAMPLER, 128}};
        VkDescriptorPoolCreateInfo pc{VK_STRUCTURE_TYPE_DESCRIPTOR_POOL_CREATE_INFO};
        pc.maxSets = 16, pc.poolSizeCount = 4, pc.pPoolSizes = ps;
        VKCHECK(vkCreateDescriptorPool(d.dev, &pc, nullptr, &pool));
      }
      bool ok = true;
      for (uint32_t f = 0; f < kForms && ok; ++f) {
        const std::string hd = head == 0 ? fzr::imm_forms::head_text(sh.maps, sh.headVec4, (sh.flags & gx::GenForm::IndexedAttrs) != 0, false)
                                         : fzr::gen::head_text(sh.maps, fzr::gen::Head::Table);
        const std::string text = fzr::text::text_from_program(t.key.program, t.key.cls, hd);
        const fzr::text::Stages st = fzr::text::stages(text);
        const Spirv fsw = compile_glsl(st.frag, false);
        const Spirv vsw = compile_glsl(fill_vs(st.frag), true);
        if (!fsw.error.empty() || !vsw.error.empty()) {
          std::printf("vk_bench: FORMS text %zu head %d: glslang refused: %.1500s%.500s\n", ti, head, fsw.error.c_str(), vsw.error.c_str());
          write_file(fmt::format("forms-t{}-h{}-f{}.frag", ti, head, f), st.frag.data(), st.frag.size());
          ok = false;
          break;
        }
        if (std::getenv("VK_BENCH_FORMS_DUMP") != nullptr)
          write_file(fmt::format("forms-t{}-h{}-f{}.frag", ti, head, f), st.frag.data(), st.frag.size());
        One& o = one[f];
        o.fsWords = static_cast<uint32_t>(fsw.words.size());
        // the layout from the fragment text's bindings
        const std::vector<FormBinding> bs = form_bindings(st.frag);
        std::vector<VkDescriptorSetLayoutBinding> lb[4];
        for (const auto& b : bs)
          if (b.set < 4) {
            lb[b.set].push_back({b.binding, b.type, b.count, VK_SHADER_STAGE_ALL_GRAPHICS, nullptr});
            o.nsets = std::max(o.nsets, b.set + 1);
          }
        VkDescriptorSetLayout sl[4]{};
        for (uint32_t s = 0; s < o.nsets; ++s) {
          VkDescriptorSetLayoutCreateInfo sc{VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO};
          sc.bindingCount = static_cast<uint32_t>(lb[s].size()), sc.pBindings = lb[s].data();
          VKCHECK(vkCreateDescriptorSetLayout(d.dev, &sc, nullptr, &sl[s]));
        }
        VkPipelineLayoutCreateInfo lc{VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO};
        lc.setLayoutCount = o.nsets, lc.pSetLayouts = sl;
        VKCHECK(vkCreatePipelineLayout(d.dev, &lc, nullptr, &o.lay));
        VkDescriptorSetAllocateInfo dai{VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO};
        dai.descriptorPool = pool, dai.descriptorSetCount = o.nsets, dai.pSetLayouts = sl;
        VKCHECK(vkAllocateDescriptorSets(d.dev, &dai, o.sets));
        // the data: every buffer 0 but the record's: the Table head's slot 0 names record 64 (fzr_data[20].w), the record's head 0
        // (map words: layer 0, sampler 0), its block 0.5 everywhere with the Program's words at the text's own place
        uint32_t prog = UINT32_MAX;
        {
          const char* key = "uvec4 ub_prog(uint i) { uint k = gen_u + ";
          const size_t at = st.frag.find(key);
          if (at != std::string::npos)
            prog = static_cast<uint32_t>(std::strtoul(st.frag.c_str() + at + std::strlen(key), nullptr, 10));
        }
        std::vector<VkWriteDescriptorSet> wr;
        std::vector<std::unique_ptr<VkDescriptorBufferInfo>> bis;
        std::vector<std::unique_ptr<VkDescriptorImageInfo[]>> iis;
        for (const auto& b : bs) {
          VkWriteDescriptorSet x{VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET};
          x.dstSet = o.sets[b.set], x.dstBinding = b.binding, x.descriptorCount = b.count, x.descriptorType = b.type;
          if (b.type == VK_DESCRIPTOR_TYPE_STORAGE_BUFFER || b.type == VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER) {
            Buf bf = host_buffer(d, kBuf);
            std::memset(bf.p, 0, kBuf);
            auto* fl = static_cast<float*>(bf.p);
            auto* u = static_cast<uint32_t*>(bf.p);
            uint32_t base = UINT32_MAX;
            if (b.name == "B_fzr_data")
              base = 64, u[4 * 20 + 3] = 64;
            else if (b.name == "B_fzi_rec")
              base = 0;
            if (base != UINT32_MAX) {
              const uint32_t blk = base + (head == 1 ? sh.headVec4 : 0);
              for (size_t i = size_t{blk} * 4; i < kBuf / 4; ++i)
                fl[i] = 0.5f;
              if (prog != UINT32_MAX)
                std::memcpy(u + 4 * (blk + prog), t.key.program.w, sizeof(t.key.program.w));
            }
            o.bufs.push_back(bf);
            bis.push_back(std::make_unique<VkDescriptorBufferInfo>(VkDescriptorBufferInfo{bf.b, 0, b.type == VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER ? 256u : VK_WHOLE_SIZE}));
            x.pBufferInfo = bis.back().get();
          } else {
            iis.push_back(std::make_unique<VkDescriptorImageInfo[]>(b.count));
            for (uint32_t k = 0; k < b.count; ++k)
              iis.back()[k] = b.type == VK_DESCRIPTOR_TYPE_SAMPLER
                                  ? VkDescriptorImageInfo{smp, VK_NULL_HANDLE, VK_IMAGE_LAYOUT_UNDEFINED}
                                  : VkDescriptorImageInfo{VK_NULL_HANDLE, b.array2d ? arrViews[k % 8] : maps[k % 8].v, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL};
            x.pImageInfo = iis.back().get();
          }
          wr.push_back(x);
        }
        vkUpdateDescriptorSets(d.dev, static_cast<uint32_t>(wr.size()), wr.data(), 0, nullptr);
        VkShaderModule vsm = module_of(d, vsw.words), fsm = module_of(d, fsw.words);
        o.p = monolithic(d, cache, vsm, fsm, o.lay);
        o.pb[0] = o.p;
        for (uint32_t k = 1; k < 3; ++k) {
          const Spirv bw = compile_glsl(fill_vs(st.frag, kBands[k]), true);
          VkShaderModule bm = module_of(d, bw.words);
          o.pb[k] = monolithic(d, cache, bm, fsm, o.lay);
          vkDestroyShaderModule(d.dev, bm, nullptr);
        }
        vkDestroyShaderModule(d.dev, vsm, nullptr);
        vkDestroyShaderModule(d.dev, fsm, nullptr);
      }
      if (!ok)
        continue;
      double med[3][4];
      for (uint32_t bk = 0; bk < 3; ++bk) {
      std::vector<double> per[4];
      for (uint32_t r = 0; r < kRounds; ++r) {
        VkCommandBufferBeginInfo bb{VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO};
        VKCHECK(vkBeginCommandBuffer(cb, &bb));
        vkCmdResetQueryPool(cb, qp, 0, 2 * kForms);
        VkRenderingAttachmentInfo ca{VK_STRUCTURE_TYPE_RENDERING_ATTACHMENT_INFO};
        ca.imageView = color.v, ca.imageLayout = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL, ca.loadOp = VK_ATTACHMENT_LOAD_OP_CLEAR;
        ca.storeOp = VK_ATTACHMENT_STORE_OP_STORE;
        VkRenderingInfo ri{VK_STRUCTURE_TYPE_RENDERING_INFO};
        ri.renderArea = {{0, 0}, {W, H}}, ri.layerCount = 1, ri.colorAttachmentCount = 1, ri.pColorAttachments = &ca;
        for (uint32_t k = 0; k < kForms; ++k) {
          const uint32_t f = (k + r) % kForms;
          vkCmdBeginRendering(cb, &ri);
          vkCmdBindPipeline(cb, VK_PIPELINE_BIND_POINT_GRAPHICS, one[f].pb[bk]);
          vkCmdBindDescriptorSets(cb, VK_PIPELINE_BIND_POINT_GRAPHICS, one[f].lay, 0, one[f].nsets, one[f].sets, 0, nullptr);
          set_state(d, cb, W, H);
          const uint32_t nv = bk == 0 ? 3 : 6, ni = bk == 0 ? 1 : H / kBands[bk];
          vkCmdDraw(cb, nv, ni, 0, 0);  // (a warm draw, not timed)
          vkCmdWriteTimestamp(cb, VK_PIPELINE_STAGE_BOTTOM_OF_PIPE_BIT, qp, 2 * f);
          for (uint32_t n = 0; n < kDraws; ++n)
            vkCmdDraw(cb, nv, ni, 0, 0);
          vkCmdWriteTimestamp(cb, VK_PIPELINE_STAGE_BOTTOM_OF_PIPE_BIT, qp, 2 * f + 1);
          vkCmdEndRendering(cb);
        }
        VKCHECK(vkEndCommandBuffer(cb));
        submit();
        uint64_t ts[8];
        VKCHECK(vkGetQueryPoolResults(d.dev, qp, 0, 2 * kForms, sizeof(uint64_t) * 2 * kForms, ts, 8, VK_QUERY_RESULT_64_BIT | VK_QUERY_RESULT_WAIT_BIT));  // (only the written ones: WAIT on an unwritten query never returns)
        for (uint32_t k = 0; k < kForms; ++k)
          per[k].push_back(static_cast<double>(ts[2 * k + 1] - ts[2 * k]) * d.props.limits.timestampPeriod / 1e6 / kDraws);
      }
      for (uint32_t k = 0; k < kForms; ++k) {
        std::sort(per[k].begin(), per[k].end());
        med[bk][k] = per[k][per[k].size() / 2];
      }
      }
      std::printf("vk_bench: FORMS text %zu (%u stages, indirect %d) head %s: ms a draw at %ux%u (median of %u rounds of %u): full screen %.4f, "
                  "bands of 8 rows (180 instances) %.4f, bands of 2 rows (720 instances) %.4f; fragment SPIR-V words %u\n",
                  ti, t.key.stages, w.ind ? 1 : 0, head == 0 ? "route (pairs)" : "table (course)", W, H, kRounds, kDraws, med[0][0], med[2][0],
                  med[1][0], one[0].fsWords);
      std::fflush(stdout);
      vkDeviceWaitIdle(d.dev);
      for (auto& o : one)
        for (VkPipeline p : o.pb)
          if (p != VK_NULL_HANDLE)
            vkDestroyPipeline(d.dev, p, nullptr);
      vkDestroyDescriptorPool(d.dev, pool, nullptr);
    }
  }
  vkDeviceWaitIdle(d.dev);
}

int run_device(Keys& keys, const std::vector<SpvModule>& mods, const std::filesystem::path& cacheDir, unsigned threads, int gpu,
               bool drawCost, bool perKeyLinks, bool ltoAll, bool monoAll, bool libsOn, bool unitLines, double tStart, bool forms) {
  if (!open_loader()) {
    std::fprintf(stderr, "vk_bench: no Vulkan loader\n");
    return 3;
  }
  double t0 = now_ms(), c0 = cpu_ms();
  Dev d = make_device(gpu);
  // (render1-vk38: the texts' forms this device takes; the texts emitted before the device used the defaults, both on)
  fzr::gen::set_text_forms({.wave = d.waveFragment, .nonUniform = d.arrayNonUniform});
  if (!d.waveFragment || !d.arrayNonUniform)
    std::printf("vk_bench: NOTE this device takes another text form (wave %d, non-uniform %d): only the forms pass uses it\n",
                d.waveFragment ? 1 : 0, d.arrayNonUniform ? 1 : 0);
  row({"device", 1, 1, now_ms() - t0, now_ms() - t0, cpu_ms() - c0});
  t0 = now_ms();
  const auto pcPath = cacheDir / "pipeline_cache.bin";
  const std::vector<uint8_t> pcData = read_file(pcPath);
  VkPipelineCacheCreateInfo pci{VK_STRUCTURE_TYPE_PIPELINE_CACHE_CREATE_INFO};
  pci.initialDataSize = pcData.size(), pci.pInitialData = pcData.data();
  VkPipelineCache cache;
  VKCHECK(vkCreatePipelineCache(d.dev, &pci, nullptr, &cache));
  row({"pipeline cache read", 1, 1, now_ms() - t0, now_ms() - t0, 0});
  std::printf("vk_bench: pipeline cache read: %zu bytes\n", pcData.size());
  // ---- the libraries ----
  std::vector<size_t> vsMods, fsMods;
  for (size_t i = 0; i < mods.size(); ++i)
    (mods[i].vertex ? vsMods : fsMods).push_back(i);
  std::vector<VkPipeline> lib(mods.size(), VK_NULL_HANDLE);
  // ---- the combinations the game draws (its state is data: one pipeline per text's (VS, FS) pair) ----
  std::vector<std::pair<uint32_t, uint32_t>> combos;
  {
    std::set<std::pair<uint32_t, uint32_t>> seen;
    for (const auto& t : keys.texts)
      if (seen.insert({t.vs, t.fs}).second)
        combos.emplace_back(t.vs, t.fs);
  }
  double tReady = 0;
  VkPipeline vi = VK_NULL_HANDLE, fo = VK_NULL_HANDLE;
  std::vector<VkPipeline> linked;
  if (libsOn) {
  t0 = now_ms(), c0 = cpu_ms();
  vi = library(d, cache, VK_GRAPHICS_PIPELINE_LIBRARY_VERTEX_INPUT_INTERFACE_BIT_EXT, VK_NULL_HANDLE, ltoAll);
  row({"lib vertex input", 1, 1, now_ms() - t0, now_ms() - t0, cpu_ms() - c0});
  t0 = now_ms(), c0 = cpu_ms();
  double sum = run_jobs(vsMods.size(), threads, [&](size_t i) {
    const size_t m = vsMods[i];
    VkShaderModule sm = module_of(d, *mods[m].words);
    const double tl = now_ms();
    lib[m] = library(d, cache, VK_GRAPHICS_PIPELINE_LIBRARY_PRE_RASTERIZATION_SHADERS_BIT_EXT, sm, ltoAll);
    vkDestroyShaderModule(d.dev, sm, nullptr);
    if (unitLines) {  // (--units 1: each vertex library's own time, by its first text: the dump's t<text>)
      uint32_t first = 0;
      while (first < keys.texts.size() && keys.texts[first].vs != m)
        ++first;
      std::printf("vk_bench: UNIT vs module %zu text %u words %zu: %.1f ms\n", m, first, mods[m].words->size(), now_ms() - tl);
    }
  });
  row({"lib pre-raster (VS)", vsMods.size(), vsMods.size(), now_ms() - t0, sum, cpu_ms() - c0});
  t0 = now_ms(), c0 = cpu_ms();
  sum = run_jobs(fsMods.size(), threads, [&](size_t i) {
    const size_t m = fsMods[i];
    VkShaderModule sm = module_of(d, *mods[m].words);
    lib[m] = library(d, cache, VK_GRAPHICS_PIPELINE_LIBRARY_FRAGMENT_SHADER_BIT_EXT, sm, ltoAll);
    vkDestroyShaderModule(d.dev, sm, nullptr);
  });
  row({"lib fragment (FS)", fsMods.size(), fsMods.size(), now_ms() - t0, sum, cpu_ms() - c0});
  t0 = now_ms(), c0 = cpu_ms();
  fo = library(d, cache, VK_GRAPHICS_PIPELINE_LIBRARY_FRAGMENT_OUTPUT_INTERFACE_BIT_EXT, VK_NULL_HANDLE, ltoAll);
  row({"lib fragment output", 1, 1, now_ms() - t0, now_ms() - t0, cpu_ms() - c0});
  // ---- the links ----
  linked.resize(combos.size());
  t0 = now_ms(), c0 = cpu_ms();
  sum = run_jobs(combos.size(), threads, [&](size_t i) {
    const VkPipeline libs[4] = {vi, lib[combos[i].first], lib[combos[i].second], fo};
    linked[i] = link(d, cache, libs, false);
  });
  row({"link (fast, per combo)", combos.size(), combos.size(), now_ms() - t0, sum, cpu_ms() - c0});
  tReady = now_ms() - tStart;
  if (ltoAll) {  // (--lto 1: the libraries keep what an optimised link needs; every combination linked again, link-time optimised)
    std::vector<VkPipeline> opt(combos.size());
    t0 = now_ms(), c0 = cpu_ms();
    sum = run_jobs(combos.size(), threads, [&](size_t i) {
      const VkPipeline libs[4] = {vi, lib[combos[i].first], lib[combos[i].second], fo};
      opt[i] = link(d, cache, libs, true);
    });
    row({"link (LTO, per combo)", combos.size(), combos.size(), now_ms() - t0, sum, cpu_ms() - c0});
    for (VkPipeline p : opt)
      vkDestroyPipeline(d.dev, p, nullptr);
  }
  if (perKeyLinks) {  // (an upper bound: one fast link for each of today's pipelines, as if no state were data)
    std::vector<VkPipeline> per(keys.pipes.size());
    t0 = now_ms(), c0 = cpu_ms();
    sum = run_jobs(keys.pipes.size(), threads, [&](size_t i) {
      const Text& t = keys.texts[keys.pipes[i].text];
      const VkPipeline libs[4] = {vi, lib[t.vs], lib[t.fs], fo};
      per[i] = link(d, cache, libs, false);
    });
    row({"link (fast, per today's)", keys.pipes.size(), keys.pipes.size(), now_ms() - t0, sum, cpu_ms() - c0});
    for (VkPipeline p : per)
      vkDestroyPipeline(d.dev, p, nullptr);
  }
  }  // (libsOn)
  if (monoAll) {  // (--mono 1: every combination made whole, its state all dynamic as the links': no library)
    std::vector<VkShaderModule> sm(mods.size(), VK_NULL_HANDLE);
    for (size_t m = 0; m < mods.size(); ++m)
      sm[m] = module_of(d, *mods[m].words);
    std::vector<VkPipeline> whole(combos.size());
    t0 = now_ms(), c0 = cpu_ms();
    double sumM = run_jobs(combos.size(), threads, [&](size_t i) { whole[i] = monolithic(d, cache, sm[combos[i].first], sm[combos[i].second]); });
    row({"monolithic (per combo)", combos.size(), combos.size(), now_ms() - t0, sumM, cpu_ms() - c0});
    std::printf("vk_bench: TOTAL every combination monolithic at %.1f ms from the program's start\n", now_ms() - tStart);
    for (VkPipeline p : whole)
      vkDestroyPipeline(d.dev, p, nullptr);
    for (VkShaderModule m : sm)
      vkDestroyShaderModule(d.dev, m, nullptr);
  }
  t0 = now_ms();
  size_t n = 0;
  VKCHECK(vkGetPipelineCacheData(d.dev, cache, &n, nullptr));
  std::vector<uint8_t> out(n);
  VKCHECK(vkGetPipelineCacheData(d.dev, cache, &n, out.data()));
  write_file(pcPath, out.data(), n);
  row({"pipeline cache store", 1, 1, now_ms() - t0, now_ms() - t0, 0});
  std::printf("vk_bench: pipeline cache stored: %zu bytes\n", n);
  std::printf("vk_bench: UNITS libraries: vertex input 1, pre-raster %zu, fragment %zu, fragment output 1 (%zu in all); fast links %zu "
              "(today's pipelines %zu)\n", vsMods.size(), fsMods.size(), vsMods.size() + fsMods.size() + 2, combos.size(), keys.pipes.size());
  std::printf("vk_bench: TOTAL every pipeline the seed draws ready at %.1f ms from the program's start (the seed's read included)\n", tReady);
  if (drawCost)
    draw_cost(d, keys, mods, cache);
  if (forms)
    draw_forms(d, keys, cache);
  vkDeviceWaitIdle(d.dev);
  for (VkPipeline p : linked)
    vkDestroyPipeline(d.dev, p, nullptr);
  for (VkPipeline p : lib)
    vkDestroyPipeline(d.dev, p, nullptr);
  vkDestroyPipeline(d.dev, vi, nullptr);
  vkDestroyPipeline(d.dev, fo, nullptr);
  vkDestroyPipelineCache(d.dev, cache, nullptr);
  std::printf("vk_bench: done, %.1f ms in all\n", now_ms() - tStart);
  return 0;
}
}  // namespace
