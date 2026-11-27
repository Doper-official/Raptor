#include "systems/virtual_shadow_map_system.hpp"

//std
#include <array>
#include <stdexcept>

namespace rap {
	
	VirtualShadowMapSystem::VirtualShadowMapSystem(
		RaptorDevice& device
	) : device{ device } {
		
		createDepthAtlas();
		createRenderPass();
		createFramebuffer();
		initialiseAtlas();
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
	}
}