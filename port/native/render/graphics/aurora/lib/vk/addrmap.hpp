// SPDX-License-Identifier: MPL-2.0
// This Source Code Form is subject to the terms of the Mozilla Public License, v. 2.0. If a copy of the MPL was not
// distributed with this file, You can obtain one at https://mozilla.org/MPL/2.0/.
#pragma once
// (amd-6) THE FAULT ADDRESS's OWNER: AURORA_VK_TRY's `addrmap` (off by default). VK_EXT_device_fault names the GPU (virtual)
// address a lost device faulted at, but the game never learns where its memory lies in the GPU's address space, so the address
// names nothing of ours. With the word, where the driver offers them: VK_EXT_debug_utils (instance) and
// VK_EXT_device_address_binding_report (device): the driver tells every GPU address range it binds and unbinds (a memory
// allocation: VMA's blocks, the plain images and buffers), each with its object. Kept for the run (a few hundred rows); at a
// device fault (lost.cpp) each faulting address is said against them: the range it lies in (bound now, or unbound earlier: when),
// the range it lies just past, and in that range which of our buffers and images (VMA's place in its block, or a plain
// allocation's whole memory; made by whom, let go when) holds that offset. Without the word (or without the extension): one line
// says the address's owner cannot be learnt.
#include "device.hpp"

#include <cstdint>

namespace aurora::vk::addrmap {
bool on() noexcept;  // (vk_try("addrmap"), read once)
// (vk_core.inl make_instance) whether to ask for VK_EXT_debug_utils; the instance made: the messenger made on it
bool want_instance_extension() noexcept;
void instance_made(VkInstance inst, bool debugUtils) noexcept;
// (vk_core.inl make_device) the feature asked where offered: true when it was (the caller chains `feature` and enables the extension)
bool want_device_feature(VkPhysicalDevice phys, bool listed, VkPhysicalDeviceAddressBindingReportFeaturesEXT& feature) noexcept;
void install(const Dev& d) noexcept;  // (VK_DEVICE_MADE: the plain allocations' binds watched)
// (device.cpp) our objects: a VMA one (its memory and place from VMA), let go
void made(uint64_t handle, const char* kind, VkDeviceMemory memory, VkDeviceSize offset, VkDeviceSize size, const char* what) noexcept;
void let_go(uint64_t handle) noexcept;
// (lost.cpp, at a device fault) the address [address & ~(precision - 1), + precision) said against the ranges and our objects
void say(uint64_t address, uint64_t precision) noexcept;
}  // namespace aurora::vk::addrmap
