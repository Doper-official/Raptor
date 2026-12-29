#pragma once

//my libs
#include "rap_device.hpp"
#include "rap_image.hpp"
#include "buffers/rap_buffer.hpp"
#include "rap_pipeline.hpp"
#include "rap_frame_info.hpp"
#include "rap_model.hpp"

//glm
#include <glm/glm.hpp>

//std
#include <memory>
#include <cstdint>
#include <vector>

namespace rap {

	class VirtualShadowMapSystem {
	public:
		static constexpr uint32_t VIRTUAL_RESOLUTION = 16384;
		static constexpr uint32_t PAGE_SIZE = 128;

		static constexpr uint32_t VIRTUAL_PAGE_COUNT =
			VIRTUAL_RESOLUTION / PAGE_SIZE;

		static constexpr uint32_t VIRTUAL_PAGE_TABLE_SIZE =
			VIRTUAL_PAGE_COUNT * VIRTUAL_PAGE_COUNT;

		static constexpr uint32_t ATLAS_PAGE_COUNT = 32;

		static constexpr uint32_t PHYSICAL_PAGE_COUNT =
			ATLAS_PAGE_COUNT * ATLAS_PAGE_COUNT;

		static constexpr uint32_t ATLAS_SIZE =
			ATLAS_PAGE_COUNT * PAGE_SIZE;

		static constexpr uint32_t INVALID_PAGE = 0xFFFFFFFFu;

		explicit VirtualShadowMapSystem(RaptorDevice& device);
		~VirtualShadowMapSystem();

		VirtualShadowMapSystem(const VirtualShadowMapSystem&) = delete;
		VirtualShadowMapSystem& operator=(const VirtualShadowMapSystem&) = delete;

		//physical atlas
		VkImage getAtlasImage() const;
		VkImageView getAtlasImageView() const;
		VkFormat getDepthFormat() const;
		VkSampler getAtlasSampler() const;

		//virtual page table
		VkImage getPageTableImage() const;
		VkImageView getPageTableImageView() const;
		VkFormat getPageTableFormat() const;

		//page management
		uint32_t allocatePage(
			uint32_t virtualPageX,
			uint32_t virtualPageY
		);

		void releasePage(
			uint32_t virtualPageX,
			uint32_t virtualPageY
		);

		uint32_t getPhysicalPage(
			uint32_t virtualPageX,
			uint32_t virtualPageY
		) const;

		uint32_t getAllocatedPageCount() const;

		//records the cpu page-table mirror uploaded into a command buffer
		//call before gpu shaders consume the page table
		void uploadPageTable(VkCommandBuffer commandBuffer);

		void beginPageRendering(
			VkCommandBuffer commandBuffer,
			uint32_t physicalPage
		);

		void endPageRendering(
			VkCommandBuffer commandBuffer
		);

		void prepareAtlasForSampling(
			VkCommandBuffer commandBuffer
		);

		void prepareAtlasForRendering(
			VkCommandBuffer commandBuffer
		);

		void render(
			FrameInfo& frameInfo,
			const glm::mat4& lightViewProjection,
			const std::vector<uint32_t>& requestedPages
		);
		
	private:
		void createDepthAtlas();
		void createRenderPass();
		void createFramebuffer();
		void initialiseAtlas();

		void createPipelineLayout();
		void createPipeline();

		void createPageTable();
		void initialisePageTable();

		glm::mat4 calculatePageLightViewProjection(
			uint32_t virtualPageX,
			uint32_t virtualPageY,
			const glm::mat4& lightViewProjection
		) const;

		uint32_t getVirtualPageIndex(
			uint32_t x,
			uint32_t y
		) const;

		void validateVirtualPage(
			uint32_t x,
			uint32_t y
		) const;

		void updatePageAllocation(
			const std::vector<uint32_t>& requestedPages
		);

		void cleanup();

		RaptorDevice& device;

		//physical depth atlas
		VkFormat depthFormat = VK_FORMAT_UNDEFINED;

		std::unique_ptr<RaptorImage> depthAtlas;

		VkRenderPass renderPass = VK_NULL_HANDLE;
		VkFramebuffer framebuffer = VK_NULL_HANDLE;

		VkImageLayout atlasLayout =
			VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL;
		bool isPageRendering = false;

		//gpu resident page table
		static constexpr VkFormat PAGE_TABLE_FORMAT =
			VK_FORMAT_R32_UINT;

		VkImage pageTableImage = VK_NULL_HANDLE;
		VkDeviceMemory pageTableMemory = VK_NULL_HANDLE;
		VkImageView pageTableImageView = VK_NULL_HANDLE;

		VkImageLayout pageTableLayout =
			VK_IMAGE_LAYOUT_UNDEFINED;

		std::unique_ptr<RapBuffer> pageTableStagingBuffer;

		//cpu allocation mirror
		std::vector<uint32_t> pageTable;

		//Free physical pages
		std::vector<uint32_t> freePages;

		//shadow page cache
		std::vector<uint8_t> dirtyPages;

		uint64_t cachedSceneSignature = 0;
		bool hasCachedSceneSignature = false;

		uint32_t allocatedPageCount = 0;

		VkPipelineLayout pipelineLayout{ VK_NULL_HANDLE };
		std::unique_ptr<RaptorPipeline> pipeline;
	};
}