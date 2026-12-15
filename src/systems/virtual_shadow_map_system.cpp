#include "systems/virtual_shadow_map_system.hpp"

//my libs
#include "rap_frame_info.hpp"

//glm
#include <glm/glm.hpp>

//std
#include <array>
#include <stdexcept>
#include <algorithm>
#include <cstdint>
#include <limits>
#include <cstring>
#include <iostream>

namespace {
	struct ShadowPushConstants {
		glm::mat4 lightViewProjection{ 1.f };
		glm::mat4 modelMatrix{ 1.f };
	};

	static_assert(sizeof(ShadowPushConstants) == 128);

	uint64_t calculateShadowSceneSignature(
		rap::FrameInfo& frameInfo,
		const glm::mat4& lightViewProjection
	) {
		uint64_t hash = 14695981039346656037ull;

		auto combine = [&hash](uint64_t value) {
			hash ^= value;
			hash *= 1099511628211ull;
		};

		auto hashMatrix = [&combine](const glm::mat4& matrix) {
			for (uint32_t column = 0; column < 4; ++column) {
				for (uint32_t row = 0; row < 4; ++row) {
					uint32_t bits = 0;
					const float value = matrix[column][row];

					std::memcpy(&bits, &value, sizeof(bits));
					combine(bits);
				}
			}
		};

		hashMatrix(lightViewProjection);

		for (auto& [id, object] : frameInfo.gameObjects) {
			if (!object.model) {
				continue;
			}

			combine(id);
			combine(
				reinterpret_cast<uintptr_t>(object.model.get())
			);

			hashMatrix(object.transform.mat4());
		}

		return hash;
	}
}

namespace rap {
	
	VirtualShadowMapSystem::VirtualShadowMapSystem(
		RaptorDevice& device
	) : device{ device } {

		//initialise the virtual page table
		pageTable.resize(
			VIRTUAL_PAGE_TABLE_SIZE,
			INVALID_PAGE
		);

		//initialise da dirtypages
		dirtyPages.resize(VIRTUAL_PAGE_TABLE_SIZE, 0);

		//fill the physical page allocator
		freePages.reserve(PHYSICAL_PAGE_COUNT);

		for (uint32_t i = PHYSICAL_PAGE_COUNT; i > 0; --i) {
			freePages.push_back(i - 1);
		}
		
		createDepthAtlas();
		createRenderPass();
		createFramebuffer();

		createPipelineLayout();
		createPipeline();

		initialiseAtlas();
		createPageTable();
		initialisePageTable();
	}

	VirtualShadowMapSystem::~VirtualShadowMapSystem() {
		vkDeviceWaitIdle(device.device());
		cleanup();
	}

	void VirtualShadowMapSystem::createDepthAtlas() {

		depthFormat = device.findSupportedFormat(
			{
				VK_FORMAT_D32_SFLOAT,
				VK_FORMAT_D24_UNORM_S8_UINT,
				VK_FORMAT_D32_SFLOAT_S8_UINT
			},
			VK_IMAGE_TILING_OPTIMAL,
			VK_FORMAT_FEATURE_DEPTH_STENCIL_ATTACHMENT_BIT |
			VK_FORMAT_FEATURE_SAMPLED_IMAGE_BIT
		);

		depthAtlas = std::make_unique<RaptorImage>(
			device,
			VkExtent2D{ ATLAS_SIZE, ATLAS_SIZE },
			depthFormat,
			VK_IMAGE_USAGE_DEPTH_STENCIL_ATTACHMENT_BIT |
			VK_IMAGE_USAGE_SAMPLED_BIT |
			VK_IMAGE_USAGE_TRANSFER_DST_BIT,
			VK_IMAGE_ASPECT_DEPTH_BIT
		);
	}

	void VirtualShadowMapSystem::createPageTable() {

		//verify that R32 supports storage and sampling.
		VkFormat supportedFormat = device.findSupportedFormat(
			{ PAGE_TABLE_FORMAT },
			VK_IMAGE_TILING_OPTIMAL,
			VK_FORMAT_FEATURE_STORAGE_IMAGE_BIT |
			VK_FORMAT_FEATURE_SAMPLED_IMAGE_BIT
		);

		if (supportedFormat != PAGE_TABLE_FORMAT) {
			throw std::runtime_error(
				"R32_UINT page table format unavailable"
			);
		}

		VkImageCreateInfo imageInfo{};

		imageInfo.sType = VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO;
		imageInfo.imageType = VK_IMAGE_TYPE_2D;
		imageInfo.extent.width = VIRTUAL_PAGE_COUNT;
		imageInfo.extent.height = VIRTUAL_PAGE_COUNT;
		imageInfo.extent.depth = 1;
		imageInfo.mipLevels = 1;
		imageInfo.arrayLayers = 1;
		imageInfo.format = PAGE_TABLE_FORMAT;
		imageInfo.tiling = VK_IMAGE_TILING_OPTIMAL;
		imageInfo.initialLayout = VK_IMAGE_LAYOUT_UNDEFINED;
		imageInfo.usage =
			VK_IMAGE_USAGE_STORAGE_BIT |
			VK_IMAGE_USAGE_SAMPLED_BIT |
			VK_IMAGE_USAGE_TRANSFER_DST_BIT;
		imageInfo.samples = VK_SAMPLE_COUNT_1_BIT;
		imageInfo.sharingMode = VK_SHARING_MODE_EXCLUSIVE;

		device.createImageWithInfo(
			imageInfo,
			VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT,
			pageTableImage,
			pageTableMemory
		);
		
		//create the imageView
		VkImageViewCreateInfo viewInfo{};
		viewInfo.sType = VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO;
		viewInfo.image = pageTableImage;
		viewInfo.viewType = VK_IMAGE_VIEW_TYPE_2D;
		viewInfo.format = PAGE_TABLE_FORMAT;

		viewInfo.subresourceRange.aspectMask =
			VK_IMAGE_ASPECT_COLOR_BIT;

		viewInfo.subresourceRange.baseMipLevel = 0;
		viewInfo.subresourceRange.levelCount = 1;
		viewInfo.subresourceRange.baseArrayLayer = 0;
		viewInfo.subresourceRange.layerCount = 1;

		if (vkCreateImageView(
			device.device(),
			&viewInfo,
			nullptr,
			&pageTableImageView
		) != VK_SUCCESS) {
			throw std::runtime_error(
				"failed to create vsm page table image view"
			);
		}
		//create CPU-visible staging buffer
		const VkDeviceSize pageTableSize =
			sizeof(uint32_t) * VIRTUAL_PAGE_TABLE_SIZE;

		pageTableStagingBuffer = std::make_unique<RapBuffer>(
			device,
			pageTableSize,
			1,
			VK_BUFFER_USAGE_TRANSFER_SRC_BIT,
			VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT |
			VK_MEMORY_PROPERTY_HOST_COHERENT_BIT
		);

		if (pageTableStagingBuffer->map() != VK_SUCCESS) {
			throw std::runtime_error(
				"failed to map vsm page table staging buffer"
			);
		}
	}

	void VirtualShadowMapSystem::uploadPageTable(
		VkCommandBuffer commandBuffer
	) {

		const VkDeviceSize pageTableSize =
			sizeof(uint32_t) * VIRTUAL_PAGE_TABLE_SIZE;

		//copy cpu page-table data into the staging buffer
		pageTableStagingBuffer->writeToBuffer(
			pageTable.data(),
			pageTableSize
		);

		//transition pagetable image into transfer destination layout
		VkImageMemoryBarrier toTransfer{};

		toTransfer.sType =
			VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER;

		toTransfer.oldLayout = pageTableLayout;

		toTransfer.newLayout =
			VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL;

		toTransfer.srcQueueFamilyIndex =
			VK_QUEUE_FAMILY_IGNORED;
		
		toTransfer.dstQueueFamilyIndex =
			VK_QUEUE_FAMILY_IGNORED;

		toTransfer.image = pageTableImage;

		toTransfer.subresourceRange.aspectMask =
			VK_IMAGE_ASPECT_COLOR_BIT;

		toTransfer.subresourceRange.levelCount = 1;
		toTransfer.subresourceRange.layerCount = 1;

		toTransfer.srcAccessMask =
			pageTableLayout == VK_IMAGE_LAYOUT_UNDEFINED
			? 0
			: VK_ACCESS_SHADER_READ_BIT |
			VK_ACCESS_SHADER_WRITE_BIT;

		toTransfer.dstAccessMask =
			VK_ACCESS_TRANSFER_WRITE_BIT;

		vkCmdPipelineBarrier(
			commandBuffer,
			pageTableLayout == VK_IMAGE_LAYOUT_UNDEFINED
			? VK_PIPELINE_STAGE_TOP_OF_PIPE_BIT
			: VK_PIPELINE_STAGE_ALL_COMMANDS_BIT,
			VK_PIPELINE_STAGE_TRANSFER_BIT,
			0,
			0, nullptr,
			0, nullptr,
			1, &toTransfer
		);

		//Copy Staging Buffer into the GPU image

		VkBufferImageCopy copyRegion{};

		copyRegion.bufferOffset = 0;
		copyRegion.bufferRowLength = 0;
		copyRegion.bufferImageHeight = 0;

		copyRegion.imageSubresource.aspectMask =
			VK_IMAGE_ASPECT_COLOR_BIT;

		copyRegion.imageSubresource.mipLevel = 0;
		copyRegion.imageSubresource.baseArrayLayer = 0;
		copyRegion.imageSubresource.layerCount = 1;

		copyRegion.imageOffset = { 0, 0, 0 };

		copyRegion.imageExtent = {
			VIRTUAL_PAGE_COUNT,
			VIRTUAL_PAGE_COUNT,
			1
		};

		vkCmdCopyBufferToImage(
			commandBuffer,
			pageTableStagingBuffer->getBuffer(),
			pageTableImage,
			VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL,
			1,
			&copyRegion
		);

		//make uploaded data available to shaders
		VkImageMemoryBarrier toShader{};

		toShader.sType =
			VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER;

		toShader.oldLayout =
			VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL;

		toShader.newLayout =
			VK_IMAGE_LAYOUT_GENERAL;

		toShader.srcQueueFamilyIndex =
			VK_QUEUE_FAMILY_IGNORED;

		toShader.dstQueueFamilyIndex =
			VK_QUEUE_FAMILY_IGNORED;

		toShader.image = pageTableImage;

		toShader.subresourceRange =
			toTransfer.subresourceRange;

		toShader.srcAccessMask =
			VK_ACCESS_TRANSFER_WRITE_BIT;

		toShader.dstAccessMask =
			VK_ACCESS_SHADER_READ_BIT;

		vkCmdPipelineBarrier(
			commandBuffer,
			VK_PIPELINE_STAGE_TRANSFER_BIT,
			VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT,
			0,
			0, nullptr,
			0, nullptr,
			1, &toShader
		);

		pageTableLayout = VK_IMAGE_LAYOUT_GENERAL;
	}

	void VirtualShadowMapSystem::initialisePageTable() {

		VkCommandBuffer commandBuffer =
			device.beginSingleTimeCommands();

		uploadPageTable(commandBuffer);

		device.endSingleTimeCommands(commandBuffer);
	}

	void VirtualShadowMapSystem::createRenderPass() {

		VkAttachmentDescription depthAttachment{};

		depthAttachment.format = depthFormat;
		depthAttachment.samples = VK_SAMPLE_COUNT_1_BIT;

		//preserve the previously rendered pages
		depthAttachment.loadOp = VK_ATTACHMENT_LOAD_OP_LOAD;
		depthAttachment.storeOp = VK_ATTACHMENT_STORE_OP_STORE;

		depthAttachment.stencilLoadOp = VK_ATTACHMENT_LOAD_OP_DONT_CARE;
		depthAttachment.stencilStoreOp = VK_ATTACHMENT_STORE_OP_DONT_CARE;

		depthAttachment.initialLayout =
			VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL;

		depthAttachment.finalLayout =
			VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL;

		VkAttachmentReference depthReference{};

		depthReference.attachment = 0;
		depthReference.layout =
			VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL;

		VkSubpassDescription subpass{};

		subpass.pipelineBindPoint =
			VK_PIPELINE_BIND_POINT_GRAPHICS;

		subpass.pDepthStencilAttachment = &depthReference;
		
		std::array<VkSubpassDependency, 2> dependencies{};

		// Previous operations -> shadow rendering
		dependencies[0].srcSubpass = VK_SUBPASS_EXTERNAL;
		dependencies[0].dstSubpass = 0;

		dependencies[0].srcStageMask =
			VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT |
			VK_PIPELINE_STAGE_LATE_FRAGMENT_TESTS_BIT;

		dependencies[0].dstStageMask =
			VK_PIPELINE_STAGE_EARLY_FRAGMENT_TESTS_BIT |
			VK_PIPELINE_STAGE_LATE_FRAGMENT_TESTS_BIT;

		dependencies[0].srcAccessMask =
			VK_ACCESS_SHADER_READ_BIT |
			VK_ACCESS_DEPTH_STENCIL_ATTACHMENT_WRITE_BIT;

		dependencies[0].dstAccessMask =
			VK_ACCESS_DEPTH_STENCIL_ATTACHMENT_READ_BIT |
			VK_ACCESS_DEPTH_STENCIL_ATTACHMENT_WRITE_BIT;

		// Shadow rendering -> subsequent shader reads
		dependencies[1].srcSubpass = 0;
		dependencies[1].dstSubpass = VK_SUBPASS_EXTERNAL;

		dependencies[1].srcStageMask =
			VK_PIPELINE_STAGE_LATE_FRAGMENT_TESTS_BIT;

		dependencies[1].dstStageMask =
			VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT;

		dependencies[1].srcAccessMask =
			VK_ACCESS_DEPTH_STENCIL_ATTACHMENT_WRITE_BIT;

		dependencies[1].dstAccessMask =
			VK_ACCESS_SHADER_READ_BIT;

		dependencies[0].dependencyFlags =
			VK_DEPENDENCY_BY_REGION_BIT;

		dependencies[1].dependencyFlags =
			VK_DEPENDENCY_BY_REGION_BIT;

		VkRenderPassCreateInfo info{};

		info.sType = VK_STRUCTURE_TYPE_RENDER_PASS_CREATE_INFO;
		info.attachmentCount = 1;
		info.pAttachments = &depthAttachment;
		info.subpassCount = 1;
		info.pSubpasses = &subpass;
		info.dependencyCount =
			static_cast<uint32_t>(dependencies.size());
		info.pDependencies = dependencies.data();

		if (vkCreateRenderPass(
			device.device(),
			&info,
			nullptr,
			&renderPass
		) != VK_SUCCESS) {
			throw std::runtime_error(
				"failed to create vsm renderpass"
			);
		}
	}

	void VirtualShadowMapSystem::createFramebuffer() {

		VkImageView attachment =
			depthAtlas->getImageView();

		VkFramebufferCreateInfo info{};

		info.sType = VK_STRUCTURE_TYPE_FRAMEBUFFER_CREATE_INFO;
		info.renderPass = renderPass;
		info.attachmentCount = 1;
		info.pAttachments = &attachment;
		info.width = ATLAS_SIZE;
		info.height = ATLAS_SIZE;
		info.layers = 1;

		if (vkCreateFramebuffer(
			device.device(),
			&info,
			nullptr,
			&framebuffer
		) != VK_SUCCESS) {
			throw std::runtime_error(
				"failed to create vsm framebuffer"
			);
		}
	}

	void VirtualShadowMapSystem::initialiseAtlas() {

		VkCommandBuffer commandBuffer =
			device.beginSingleTimeCommands();

		VkImageMemoryBarrier toTransfer{};

		toTransfer.sType =
			VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER;

		toTransfer.oldLayout =
			VK_IMAGE_LAYOUT_UNDEFINED;

		toTransfer.newLayout =
			VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL;

		toTransfer.srcQueueFamilyIndex =
			VK_QUEUE_FAMILY_IGNORED;

		toTransfer.dstQueueFamilyIndex =
			VK_QUEUE_FAMILY_IGNORED;

		toTransfer.image = depthAtlas->getImage();

		toTransfer.subresourceRange.aspectMask =
			VK_IMAGE_ASPECT_DEPTH_BIT;

		toTransfer.subresourceRange.levelCount = 1;
		toTransfer.subresourceRange.layerCount = 1;

		toTransfer.dstAccessMask =
			VK_ACCESS_TRANSFER_WRITE_BIT;

		vkCmdPipelineBarrier(
			commandBuffer,
			VK_PIPELINE_STAGE_TOP_OF_PIPE_BIT,
			VK_PIPELINE_STAGE_TRANSFER_BIT,
			0,
			0, nullptr,
			0, nullptr,
			1, &toTransfer
		);

		VkClearDepthStencilValue clearValue{};
		clearValue.depth = 1.f;
		clearValue.stencil = 0;

		VkImageSubresourceRange range{};

		range.aspectMask = VK_IMAGE_ASPECT_DEPTH_BIT;
		range.levelCount = 1;
		range.layerCount = 1;

		vkCmdClearDepthStencilImage(
			commandBuffer,
			depthAtlas->getImage(),
			VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL,
			&clearValue,
			1,
			&range
		);

		VkImageMemoryBarrier toDepth{};

		toDepth.sType =
			VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER;

		toDepth.oldLayout =
			VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL;

		toDepth.newLayout =
			VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL;

		toDepth.srcQueueFamilyIndex =
			VK_QUEUE_FAMILY_IGNORED;

		toDepth.dstQueueFamilyIndex =
			VK_QUEUE_FAMILY_IGNORED;

		toDepth.image = depthAtlas->getImage();

		toDepth.subresourceRange = range;

		toDepth.srcAccessMask =
			VK_ACCESS_TRANSFER_WRITE_BIT;

		toDepth.dstAccessMask =
			VK_ACCESS_DEPTH_STENCIL_ATTACHMENT_READ_BIT |
			VK_ACCESS_DEPTH_STENCIL_ATTACHMENT_WRITE_BIT;

		vkCmdPipelineBarrier(
			commandBuffer,
			VK_PIPELINE_STAGE_TRANSFER_BIT,
			VK_PIPELINE_STAGE_EARLY_FRAGMENT_TESTS_BIT |
			VK_PIPELINE_STAGE_LATE_FRAGMENT_TESTS_BIT,
			0,
			0, nullptr,
			0, nullptr,
			1, &toDepth
		);

		device.endSingleTimeCommands(commandBuffer);
	}

	void VirtualShadowMapSystem::beginPageRendering(
		VkCommandBuffer commandBuffer,
		uint32_t physicalPage
	) {
		if (isPageRendering) {
			throw std::runtime_error(
				"VSM page already rendering"
			);
		}

		if (physicalPage >= PHYSICAL_PAGE_COUNT) {
			throw std::runtime_error(
				"VSM physical page out of range"
			);
		}

		prepareAtlasForRendering(commandBuffer);

		const uint32_t pageX = physicalPage % ATLAS_PAGE_COUNT;
		const uint32_t pageY = physicalPage / ATLAS_PAGE_COUNT;

		const VkOffset2D offset{
			static_cast<int32_t>(pageX * PAGE_SIZE),
			static_cast<int32_t>(pageY * PAGE_SIZE)
		};

		VkRenderPassBeginInfo beginInfo{};
		beginInfo.sType = VK_STRUCTURE_TYPE_RENDER_PASS_BEGIN_INFO;
		beginInfo.renderPass = renderPass;
		beginInfo.framebuffer = framebuffer;
		beginInfo.renderArea.offset = offset;
		beginInfo.renderArea.extent = { PAGE_SIZE, PAGE_SIZE };

		vkCmdBeginRenderPass(
			commandBuffer,
			&beginInfo,
			VK_SUBPASS_CONTENTS_INLINE
		);

		//clear only tihs physical page
		//the rest of the atlas must remain untouched
		VkClearAttachment clearAttachment{};
		clearAttachment.aspectMask = VK_IMAGE_ASPECT_DEPTH_BIT;
		clearAttachment.clearValue.depthStencil = { 1.f, 0 };

		VkClearRect clearRect{};
		clearRect.rect.offset = offset;
		clearRect.rect.extent = { PAGE_SIZE, PAGE_SIZE };
		clearRect.baseArrayLayer = 0;
		clearRect.layerCount = 1;

		vkCmdClearAttachments(
			commandBuffer,
			1,
			&clearAttachment,
			1,
			&clearRect
		);

		VkViewport viewport{};
		viewport.x = static_cast<float>(offset.x);
		viewport.y = static_cast<float>(offset.y);
		viewport.width = static_cast<float>(PAGE_SIZE);
		viewport.height = static_cast<float>(PAGE_SIZE);
		viewport.minDepth = 0.f;
		viewport.maxDepth = 1.f;

		VkRect2D scissor{};
		scissor.offset = offset;
		scissor.extent = { 
			static_cast<int32_t>(PAGE_SIZE), static_cast<int32_t>(PAGE_SIZE) };

		vkCmdSetViewport(commandBuffer, 0, 1, &viewport);
		vkCmdSetScissor(commandBuffer, 0, 1, &scissor);

		isPageRendering = true;
	}

	void VirtualShadowMapSystem::endPageRendering(
		VkCommandBuffer commandBuffer
	) {
		if (!isPageRendering) {
			throw std::runtime_error(
				"VSM page rendering is not active"
			);
		}

		vkCmdEndRenderPass(commandBuffer);
		isPageRendering = false;
	}

	void VirtualShadowMapSystem::prepareAtlasForSampling(
		VkCommandBuffer commandBuffer
	) {
		if (isPageRendering) {
			throw std::runtime_error(
				"cannot sample VSM atlas during page rendering"
			);
		}

		if (atlasLayout ==
			VK_IMAGE_LAYOUT_DEPTH_STENCIL_READ_ONLY_OPTIMAL) {
			return;
		}

		if (atlasLayout !=
			VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL) {
			throw std::runtime_error(
				"unexpected VSM atlas layout"
			);
		}

		VkImageMemoryBarrier barrier{};

		barrier.sType =
			VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER;
		barrier.oldLayout = atlasLayout;
		barrier.newLayout =
			VK_IMAGE_LAYOUT_DEPTH_STENCIL_READ_ONLY_OPTIMAL;
		barrier.srcQueueFamilyIndex =
			VK_QUEUE_FAMILY_IGNORED;
		barrier.dstQueueFamilyIndex =
			VK_QUEUE_FAMILY_IGNORED;

		barrier.image = depthAtlas->getImage();

		barrier.subresourceRange.aspectMask =
			VK_IMAGE_ASPECT_DEPTH_BIT;
		
		barrier.subresourceRange.baseMipLevel = 0;
		barrier.subresourceRange.levelCount = 1;
		barrier.subresourceRange.baseArrayLayer = 0;
		barrier.subresourceRange.layerCount = 1;

		barrier.srcAccessMask =
			VK_ACCESS_DEPTH_STENCIL_ATTACHMENT_WRITE_BIT;
		barrier.dstAccessMask =
			VK_ACCESS_SHADER_READ_BIT;

		vkCmdPipelineBarrier(
			commandBuffer,
			VK_PIPELINE_STAGE_EARLY_FRAGMENT_TESTS_BIT |
			VK_PIPELINE_STAGE_LATE_FRAGMENT_TESTS_BIT,
			VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT,
			0,
			0, nullptr,
			0, nullptr,
			1, &barrier
		);

		atlasLayout =
			VK_IMAGE_LAYOUT_DEPTH_STENCIL_READ_ONLY_OPTIMAL;
	}

	void VirtualShadowMapSystem::prepareAtlasForRendering(
		VkCommandBuffer commandBuffer
	) {
		if (isPageRendering) {
			throw std::runtime_error(
				"Cannot transition VSM atlas during page rendering"
			);
		}

		if (atlasLayout ==
			VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL) {
			return;
		}

		if (atlasLayout !=
			VK_IMAGE_LAYOUT_DEPTH_STENCIL_READ_ONLY_OPTIMAL) {
			throw std::runtime_error(
				"Unexpected VSM atlas layout"
			);
		}

		VkImageMemoryBarrier barrier{};
		barrier.sType =
			VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER;

		barrier.oldLayout = atlasLayout;

		barrier.newLayout =
			VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL;

		barrier.srcQueueFamilyIndex =
			VK_QUEUE_FAMILY_IGNORED;
		barrier.dstQueueFamilyIndex =
			VK_QUEUE_FAMILY_IGNORED;

		barrier.image = depthAtlas->getImage();

		barrier.subresourceRange.aspectMask =
			VK_IMAGE_ASPECT_DEPTH_BIT;

		barrier.subresourceRange.baseMipLevel = 0;
		barrier.subresourceRange.levelCount = 1;
		barrier.subresourceRange.baseArrayLayer = 0;
		barrier.subresourceRange.layerCount = 1;

		barrier.srcAccessMask =
			VK_ACCESS_SHADER_READ_BIT;

		barrier.dstAccessMask =
			VK_ACCESS_DEPTH_STENCIL_ATTACHMENT_READ_BIT |
			VK_ACCESS_DEPTH_STENCIL_ATTACHMENT_WRITE_BIT;

		vkCmdPipelineBarrier(
			commandBuffer,
			VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT,
			VK_PIPELINE_STAGE_EARLY_FRAGMENT_TESTS_BIT |
			VK_PIPELINE_STAGE_LATE_FRAGMENT_TESTS_BIT,
			0,
			0, nullptr,
			0, nullptr,
			1, &barrier
		);

		atlasLayout =
			VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL;
	}

	void VirtualShadowMapSystem::createPipelineLayout() {

		VkPushConstantRange pushConstantRange{};
		pushConstantRange.stageFlags = VK_SHADER_STAGE_VERTEX_BIT;
		pushConstantRange.offset = 0;
		pushConstantRange.size = sizeof(ShadowPushConstants);

		VkPipelineLayoutCreateInfo pipelineLayoutInfo{};
		pipelineLayoutInfo.sType =
			VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO;
		
		pipelineLayoutInfo.pushConstantRangeCount = 1;
		pipelineLayoutInfo.pPushConstantRanges = &pushConstantRange;

		if (vkCreatePipelineLayout(
			device.device(),
			&pipelineLayoutInfo,
			nullptr,
			&pipelineLayout
		) != VK_SUCCESS) {
			throw std::runtime_error(
				"failed to create VSM pipeline layout"
			);
		}
	}

	void VirtualShadowMapSystem::createPipeline() {

		RaptorPipelineConfigInfo config{};

		RaptorPipeline::defaultPipelineConfigInfo(config);

		config.bindingDescriptions =
			RaptorModel::Vertex::getBindingDescriptions();

		config.attributeDescriptions =
			RaptorModel::Vertex::getAttributeDescriptions();

		//shadow rendering only needs vertex posisitions
		config.attributeDescriptions.resize(1);
		
		config.renderPass = renderPass;
		config.pipelineLayout = pipelineLayout;

		config.depthOnly = true;
		config.rasterizationInfo.cullMode =
			VK_CULL_MODE_NONE;

		config.rasterizationInfo.depthBiasEnable = VK_TRUE;
		config.rasterizationInfo.depthBiasConstantFactor = 1.25f;
		config.rasterizationInfo.depthBiasSlopeFactor = 1.75f;

		config.depthStencilInfo.depthTestEnable = VK_TRUE;
		config.depthStencilInfo.depthWriteEnable = VK_TRUE;
		config.depthStencilInfo.depthCompareOp = VK_COMPARE_OP_LESS;

		pipeline = std::make_unique<RaptorPipeline>(
			device,
			"shaders/shadow_map.vert.spv",
			"shaders/shadow_map.frag.spv",
			config
		);
	}

	glm::mat4 VirtualShadowMapSystem::calculatePageLightViewProjection(
		uint32_t virtualPageX,
		uint32_t virtualPageY,
		const glm::mat4& lightViewProjection
	) const {
		validateVirtualPage(virtualPageX, virtualPageY);

		//remap this virtual page's portion of the original
		//light projection to the entire physical page
		glm::mat4 pageTransform{ 1.f };

		const float pageCount =
			static_cast<float>(VIRTUAL_PAGE_COUNT);

		pageTransform[0][0] = pageCount;
		pageTransform[1][1] = -pageCount;

		pageTransform[3][0] =
			pageCount - 2.f * static_cast<float>(virtualPageX) - 1.f;

		pageTransform[3][1] =
			2.f * static_cast<float>(virtualPageY) - pageCount + 1.f;

		return pageTransform * lightViewProjection;
	}

	void VirtualShadowMapSystem::updatePageAllocation(
		FrameInfo& frameInfo,
		const glm::mat4& lightViewProjection
	) {
		const uint32_t pageCount = VIRTUAL_PAGE_COUNT;

		//mark every virtual page touched by a scene object's projected AABB
		std::vector<uint8_t> requested(VIRTUAL_PAGE_TABLE_SIZE, 0);

		std::cout << "\n--- VSM Object Page Requests ---\n";

		for (auto& [id, object] : frameInfo.gameObjects) {
			(void)id;

			if (!object.model) {
				continue;
			}

			glm::vec2 minNdc{
				std::numeric_limits<float>::max()
			};

			glm::vec2 maxNdc{
				-std::numeric_limits<float>::max()
			};

			const glm::vec3& boundsMin = object.model->getBoundsMin();
			const glm::vec3& boundsMax = object.model->getBoundsMax();

			std::cout
				<< "Bounds min: ("
				<< boundsMin.x << ", "
				<< boundsMin.y << ", "
				<< boundsMin.z << ")"
				<< " | max: ("
				<< boundsMax.x << ", "
				<< boundsMax.y << ", "
				<< boundsMax.z << ")"
				<< '\n';

			const glm::mat4 modelMatrix = object.transform.mat4();
			const glm::mat4 lightMatrix =
				lightViewProjection * object.transform.mat4();

			float minZ = std::numeric_limits<float>::max();
			float maxZ = -std::numeric_limits<float>::max();

			bool validBounds = true;

			for (uint32_t cornor = 0; cornor < 8; ++cornor) {
				const glm::vec3 localPosition{
					(cornor & 1) ? boundsMax.x : boundsMin.x,
					(cornor & 2) ? boundsMax.y : boundsMin.y,
					(cornor & 4) ? boundsMax.z : boundsMin.z
				};

				const glm::vec4 clipPosition =
					lightMatrix * glm::vec4{ localPosition, 1.f };

				if (std::abs(clipPosition.w) < 0.000001f) {
					validBounds = false;
					break;
				}

				const glm::vec3 ndc =
					glm::vec3{ clipPosition } / clipPosition.w;

				minNdc = glm::min(minNdc, glm::vec2{ ndc.x, ndc.y });
				maxNdc = glm::max(maxNdc, glm::vec2{ ndc.x, ndc.y });

				std::cout
					<< "NDC min: ("
					<< minNdc.x << ", "
					<< minNdc.y << ")"
					<< " | max: ("
					<< maxNdc.x << ", "
					<< maxNdc.y << ")"
					<< '\n';

				minZ = std::min(minZ, ndc.z);
				maxZ = std::max(maxZ, ndc.z);
			}

			if (!validBounds) {
				continue;
			}

			//entire object is outside the light's depth range?
			if (maxZ < 0.f || minZ > 1.f) {
				continue;
			}

			//entire projected rectangle is outside the lights XY range?
			if (maxNdc.x < -1.f || minNdc.x > 1.f ||
				maxNdc.y < -1.f || minNdc.y > 1.f) {
				continue;
			}

			//clip the projected rectangle to the virtual shadow map
			minNdc = glm::clamp(
				minNdc,
				glm::vec2{ -1.f },
				glm::vec2{ 1.f }
			);

			maxNdc = glm::clamp(
				maxNdc,
				glm::vec2{ -1.f },
				glm::vec2{ 1.f }
			);

			//ndc x: left to right
			const uint32_t minPageX = static_cast<uint32_t>(
				std::clamp(
					static_cast<int>(std::floor(
						(minNdc.x * 0.5f + 0.5f) * pageCount
					)),
					0,
					static_cast<int>(pageCount) - 1
				)
				);

			const uint32_t maxPageX = static_cast<uint32_t>(
				std::clamp(
					static_cast<int>(std::floor(
						(maxNdc.x * 0.5f + 0.5f) * pageCount
					)),
					0,
					static_cast<int>(pageCount) - 1
				)
				);

			//ndc y is flipped by calculateLightViewProjection()
			const uint32_t minPageY = static_cast<uint32_t>(
				std::clamp(
					static_cast<int>(std::floor(
						(0.5f - maxNdc.y * 0.5f) * pageCount
					)),
					0,
					static_cast<int>(pageCount) - 1
				)
				);

			const uint32_t maxPageY = static_cast<uint32_t>(
				std::clamp(
					static_cast<int>(std::floor(
						(0.5f - minNdc.y * 0.5f) * pageCount
					)),
					0,
					static_cast<int>(pageCount) - 1
				)
				);

			const uint32_t objectPageCount =
				(maxPageX - minPageX + 1) *
				(maxPageY - minPageY + 1);

			std::cout
				<< "Object ID: " << id
				<< " | Model: " << object.model.get()
				<< " | Position: "
				<< object.transform.translation.x << ", "
				<< object.transform.translation.y << ", "
				<< object.transform.translation.z
				<< " | Projected pages: " << objectPageCount
				<< '\n';

			//request every page touched by this projected rectangle
			for (uint32_t y = minPageY;y <= maxPageY; ++y) {
				for (uint32_t x = minPageX; x <= maxPageX; ++x) {
					const uint32_t index = getVirtualPageIndex(x, y);
					requested[index] = 1;
				}
			}
		}

		//build a list of requested virtualpage indicies
		std::vector<uint32_t> requestedIndicies;
		requestedIndicies.reserve(PHYSICAL_PAGE_COUNT);

		for (uint32_t index = 0; index < requested.size(); ++index) {
			if (requested[index]) {
				requestedIndicies.push_back(index);
			}
		}

		//if the demand exceeds physical capacity, prioritise pages near the centre of the virtual map
		const float center =
			(static_cast<float>(pageCount) - 1.f) * 0.5f;

		std::sort(
			requestedIndicies.begin(),
			requestedIndicies.end(),
			[pageCount, center](uint32_t a, uint32_t b) {
				const float ax = static_cast<float>(a % pageCount);
				const float ay = static_cast<float>(a / pageCount);

				const float bx = static_cast<float>(b % pageCount);
				const float by = static_cast<float>(b / pageCount);

				const float distanceA =
					(ax - center) * (ax - center) +
					(ay - center) * (ay - center);

				const float distanceB =
					(bx - center) * (bx - center) +
					(by - center) * (by - center);

				if (distanceA == distanceB) {
					return a < b;
				}

				return distanceA < distanceB;
			}
		);

		std::cout
			<< "VSM requested virtual pages: "
			<< requestedIndicies.size()
			<< " / " << VIRTUAL_PAGE_TABLE_SIZE
			<< '\n';

		std::cout
			<< "VSM physical capacity: "
			<< PHYSICAL_PAGE_COUNT
			<< '\n';
		if (requestedIndicies.size() > PHYSICAL_PAGE_COUNT) {
			requestedIndicies.resize(PHYSICAL_PAGE_COUNT);
		}

		//rebuild the final set of pages we can ACTUALLY keep....................................... e
		std::vector<uint8_t> selected(VIRTUAL_PAGE_TABLE_SIZE, 0);

		for (const uint32_t index : requestedIndicies) {
			selected[index] = 1;
		}


		//release pages that are no longer selected 
		for (uint32_t index = 0; index < pageTable.size(); ++index) {
			if (pageTable[index] != INVALID_PAGE && !selected[index]) {
				const uint32_t x = index % pageCount;
				const uint32_t y = index / pageCount;

				releasePage(x, y);
				dirtyPages[index] = 0;
			}
		}

		//allocated only selected pages
		for (const uint32_t index : requestedIndicies) {
			if (pageTable[index] != INVALID_PAGE) {
				continue;
			}

			const uint32_t x = index % pageCount;
			const uint32_t y = index / pageCount;

			if (allocatePage(x, y) != INVALID_PAGE) {
				dirtyPages[index] = 1;
			}
		}
	}

	void VirtualShadowMapSystem::render(
		FrameInfo& frameInfo,
		const glm::mat4& lightViewProjection
	) {
		updatePageAllocation(frameInfo, lightViewProjection);

		const uint64_t currentSignature =
			calculateShadowSceneSignature(
				frameInfo,
				lightViewProjection
			);

		if (hasCachedSceneSignature &&
			currentSignature != cachedSceneSignature) {

			//conservative invalidation rerender all allocated pages
			for (uint32_t index = 0; index < pageTable.size(); index++) {
				if (pageTable[index] != INVALID_PAGE) {
					dirtyPages[index] = 1;
				}
			}
		}

		cachedSceneSignature = currentSignature;
		hasCachedSceneSignature = true;

		uint32_t renderedPageCount = 0;

		VkCommandBuffer commandBuffer = frameInfo.commandBuffer;

		//render every allocated physical page
		for (uint32_t virtualIndex = 0; virtualIndex < pageTable.size(); ++virtualIndex) {

			const uint32_t physicalPage = pageTable[virtualIndex];

			if (physicalPage == INVALID_PAGE || !dirtyPages[virtualIndex]) {
				continue;
			}

			const uint32_t virtualPageX =
				virtualIndex % VIRTUAL_PAGE_COUNT;

			const uint32_t virtualPageY =
				virtualIndex / VIRTUAL_PAGE_COUNT;

			const glm::mat4 pageLightViewProjection =
				calculatePageLightViewProjection(
					virtualPageX,
					virtualPageY,
					lightViewProjection
				);

			//begin rendering into this atlas page
			beginPageRendering(commandBuffer, physicalPage);

			//bind the shadow graphics pipeline
			pipeline->bind(commandBuffer);

			//draw every object in da scene
			for (auto& [id, object] : frameInfo.gameObjects) {
				(void)id;

				if (!object.model) {
					continue;
				}

				ShadowPushConstants push{};
				push.lightViewProjection = pageLightViewProjection;
				push.modelMatrix = object.transform.mat4();

				vkCmdPushConstants(
					commandBuffer,
					pipelineLayout,
					VK_SHADER_STAGE_VERTEX_BIT,
					0,
					sizeof(ShadowPushConstants),
					&push
				);

				object.model->bind(commandBuffer);

				const auto& primitives = object.model->getPrimitives();

				if (primitives.empty()) {
					object.model->draw(commandBuffer);
				}
				else {
					for (const auto& primitive : primitives) {
						object.model->drawPrimitive(
							commandBuffer,
							primitive.firstIndex,
							primitive.indexCount
						);
					}
				}
			}

			endPageRendering(commandBuffer);
			dirtyPages[virtualIndex] = 0;

			++renderedPageCount;
		}

		prepareAtlasForSampling(commandBuffer);

		std::cout << "VSM rendered pages: "
			<< renderedPageCount << '\n';
	}

	//get funcs
	uint32_t VirtualShadowMapSystem::getVirtualPageIndex(
		uint32_t x,
		uint32_t y
	) const {
		return y * VIRTUAL_PAGE_COUNT + x;
	}

	void VirtualShadowMapSystem::validateVirtualPage(
		uint32_t x,
		uint32_t y
	) const {

		if (x >= VIRTUAL_PAGE_COUNT || y >= VIRTUAL_PAGE_COUNT) {
			throw std::runtime_error(
				"VSM virtual shadow map is out of range"
			);
		}
	}

	uint32_t VirtualShadowMapSystem::allocatePage(
		uint32_t virtualPageX,
		uint32_t virtualPageY
	) {

		validateVirtualPage(virtualPageX, virtualPageY);

		const uint32_t virtualIndex =
			getVirtualPageIndex(virtualPageX, virtualPageY);

		//already allocated?
		if (pageTable[virtualIndex] != INVALID_PAGE) {
			return pageTable[virtualIndex];
		}

		//if no free pages available
		if (freePages.empty()) {
			return INVALID_PAGE;
		}

		const uint32_t physicalPage = freePages.back();
		freePages.pop_back();

		pageTable[virtualIndex] = physicalPage;
		allocatedPageCount++;
		
		return physicalPage;
	}

	void VirtualShadowMapSystem::releasePage(
		uint32_t virtualPageX,
		uint32_t virtualPageY
	) {

		validateVirtualPage(virtualPageX, virtualPageY);

		const uint32_t virtualIndex =
			getVirtualPageIndex(virtualPageX, virtualPageY);

		const uint32_t physicalPage = pageTable[virtualIndex];

		if (physicalPage == INVALID_PAGE) {
			return;
		}

		pageTable[virtualIndex] = INVALID_PAGE;

		freePages.push_back(physicalPage);

		allocatedPageCount--;
	}

	uint32_t VirtualShadowMapSystem::getPhysicalPage(
		uint32_t virtualPageX,
		uint32_t virtualPageY
	) const {

		validateVirtualPage(virtualPageX, virtualPageY);

		return pageTable[
			getVirtualPageIndex(virtualPageX, virtualPageY)
		];
	}

	uint32_t VirtualShadowMapSystem::getAllocatedPageCount() const {
		return allocatedPageCount;
	}

	VkImage VirtualShadowMapSystem::getAtlasImage() const {
		return depthAtlas->getImage();
	}

	VkImageView VirtualShadowMapSystem::getAtlasImageView() const {
		return depthAtlas->getImageView();
	}

	VkFormat VirtualShadowMapSystem::getDepthFormat() const {
		return depthFormat;
	}

	VkSampler VirtualShadowMapSystem::getAtlasSampler() const {
		return depthAtlas->getSampler();
	}

	VkImage VirtualShadowMapSystem::getPageTableImage() const {
		return pageTableImage;
	}

	VkImageView VirtualShadowMapSystem::getPageTableImageView() const {
		return pageTableImageView;
	}

	VkFormat VirtualShadowMapSystem::getPageTableFormat() const {
		return PAGE_TABLE_FORMAT;
	}

	//cleanup
	void VirtualShadowMapSystem::cleanup() {

		if (framebuffer != VK_NULL_HANDLE) {
			vkDestroyFramebuffer(
				device.device(), framebuffer, nullptr);
			framebuffer = VK_NULL_HANDLE;
		}

		if (renderPass != VK_NULL_HANDLE) {
			vkDestroyRenderPass(
				device.device(), renderPass, nullptr);
			renderPass = VK_NULL_HANDLE;
		}

		depthAtlas.reset();

		pageTableStagingBuffer.reset();

		if (pageTableImageView != VK_NULL_HANDLE) {
			vkDestroyImageView(
				device.device(),
				pageTableImageView,
				nullptr
			);

			pageTableImageView = VK_NULL_HANDLE;
		}

		if (pageTableImage != VK_NULL_HANDLE) {
			vkDestroyImage(
				device.device(),
				pageTableImage,
				nullptr
			);

			pageTableImage = VK_NULL_HANDLE;
		}

		if (pageTableMemory != VK_NULL_HANDLE) {
			vkFreeMemory(
				device.device(),
				pageTableMemory,
				nullptr
			);

			pageTableMemory = VK_NULL_HANDLE;
		}

		pipeline.reset();

		if (pipelineLayout != VK_NULL_HANDLE) {
			vkDestroyPipelineLayout(
				device.device(),
				pipelineLayout,
				nullptr
			);

			pipelineLayout = VK_NULL_HANDLE;
		}
	}
}