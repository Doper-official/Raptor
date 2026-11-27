#pragma once

//my libs
#include "rap_device.hpp"
#include "rap_image.hpp"

//std
#include <memory>
#include <cstdint>

namespace rap {
	class VirtualShadowMapSystem {
	public:
		static constexpr uint32_t VIRTUAL_RESOLUTION = 16384;
		static constexpr uint32_t PAGE_SIZE = 128;

		static constexpr uint32_t VIRTUAL_PAGE_COUNT =
			VIRTUAL_RESOLUTION / PAGE_SIZE;

		static constexpr uint32_t ATLAS_PAGE_COUNT = 32;

		static constexpr uint32_t ATLAS_SIZE =
			ATLAS_PAGE_COUNT * PAGE_SIZE;

		explicit VirtualShadowMapSystem(RaptorDevice& device);
		~VirtualShadowMapSystem();

		VirtualShadowMapSystem(const VirtualShadowMapSystem&) = delete;
		VirtualShadowMapSystem& operator=(const VirtualShadowMapSystem&) = delete;

		VkImage getAtlasImage() const;
		VkImageView getAtlasImageView() const;
		VkFormat getDepthFormat() const;
		VkSampler getAtlasSampler() const;
		
	private:
		void createDepthAtlas();
		void createRenderPass();
		void createFramebuffer();
		void initialiseAtlas();
		void cleanup();

		RaptorDevice& device;

		VkFormat depthFormat = VK_FORMAT_UNDEFINED;

		std::unique_ptr<RaptorImage> depthAtlas;

		VkRenderPass renderPass = VK_NULL_HANDLE;
		VkFramebuffer framebuffer = VK_NULL_HANDLE;
	};
}