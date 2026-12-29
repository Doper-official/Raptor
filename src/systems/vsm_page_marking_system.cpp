#include "systems/vsm_page_marking_system.hpp"

//std
#include <fstream>
#include <stdexcept>
#include <string>
#include <vector>
#include <cstring>

namespace rap {
	namespace {
		std::vector<char> readSpirv(const std::string& path) {
			std::ifstream file(path, std::ios::ate | std::ios::binary);

			if (!file.is_open()) {
				throw std::runtime_error(
					"Failed to open compute shader: " + path
				);
			}

			const auto size = static_cast<size_t>(file.tellg());

			if (size == 0 || size % sizeof(uint32_t) != 0) {
				throw std::runtime_error(
					"Invalid SPIR-V file: " + path
				);
			}

			std::vector<char> code(size);

			file.seekg(0);
			file.read(
				code.data(),
				static_cast<std::streamsize>(size)
			);

			if (!file) {
				throw std::runtime_error(
					"failed to read SPIR-V file: " + path
				);
			}

			return code;
		}
	}

	VsmPageMarkingSystem::VsmPageMarkingSystem(
		RaptorDevice& device
	) : device{ device } {
		createBuffers();
		createDescriptors();
		createPipeline();
	}

	VsmPageMarkingSystem::~VsmPageMarkingSystem() {

		if (pipeline != VK_NULL_HANDLE) {
			vkDestroyPipeline(
				device.device(),
				pipeline,
				nullptr
			);
		}

		if (pipelineLayout != VK_NULL_HANDLE) {
			vkDestroyPipelineLayout(
				device.device(),
				pipelineLayout,
				nullptr
			);
		}
	}

	void VsmPageMarkingSystem::createBuffers() {
		constexpr VkDeviceSize bytes =
			sizeof(uint32_t) * VIRTUAL_PAGE_TOTAL;

		for (uint32_t i = 0;
			i < RaptorSwapChain::MAX_FRAMES_IN_FLIGHT;
			++i) {

			//GPU request buffer
			requestBuffers[i] = std::make_unique<RapBuffer>(
				device,
				bytes,
				1,
				VK_BUFFER_USAGE_STORAGE_BUFFER_BIT |
				VK_BUFFER_USAGE_TRANSFER_DST_BIT |
				VK_BUFFER_USAGE_TRANSFER_SRC_BIT,
				VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT
			);

			//CPU-readable staging buffer
			readBackBuffers[i] = std::make_unique<RapBuffer>(
				device,
				bytes,
				1,
				VK_BUFFER_USAGE_TRANSFER_DST_BIT,
				VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT |
				VK_MEMORY_PROPERTY_HOST_COHERENT_BIT
			);

			if (readBackBuffers[i]->map() != VK_SUCCESS) {
				throw std::runtime_error(
					"failed to map vsm request Readback buffer"
				);
			}

			std::memset(
				readBackBuffers[i]->getMappedMemory(),
				0,
				static_cast<size_t>(bytes)
			);
		}
	}

	void VsmPageMarkingSystem::createDescriptors() {
		descriptorSetLayout =
			RaptorDescriptorSetLayout::Builder{ device }
			.addBinding(
				0,
				VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER,
				VK_SHADER_STAGE_COMPUTE_BIT
			)
			.addBinding(
				1,
				VK_DESCRIPTOR_TYPE_STORAGE_BUFFER,
				VK_SHADER_STAGE_COMPUTE_BIT
			)
			.build();

		descriptorPool =
			RaptorDescriptorPool::Builder{ device }
			.addPoolSize(
				VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER,
				RaptorSwapChain::MAX_FRAMES_IN_FLIGHT
			)
			.addPoolSize(
				VK_DESCRIPTOR_TYPE_STORAGE_BUFFER,
				RaptorSwapChain::MAX_FRAMES_IN_FLIGHT
			)
			.setMaxSets(
				RaptorSwapChain::MAX_FRAMES_IN_FLIGHT
			)
			.build();

		for (uint32_t i = 0;
			i < RaptorSwapChain::MAX_FRAMES_IN_FLIGHT;
			++i) {

			if (!descriptorPool->allocateDescriptor(
				descriptorSetLayout->getDescriptorSetLayout(),
				descriptorSets[i])) {

				throw std::runtime_error(
					"fialed to allocated VSM page-marking descriptor set"
				);
			}

			const VkDescriptorBufferInfo bufferInfo =
				requestBuffers[i]->descriptorInfo();

			VkWriteDescriptorSet bufferWrite{};

			bufferWrite.sType =
				VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET;

			bufferWrite.dstSet = descriptorSets[i];
			bufferWrite.dstBinding = 1;
			bufferWrite.descriptorCount = 1;

			bufferWrite.descriptorType =
				VK_DESCRIPTOR_TYPE_STORAGE_BUFFER;

			bufferWrite.pBufferInfo = &bufferInfo;

			vkUpdateDescriptorSets(
				device.device(),
				1,
				&bufferWrite,
				0,
				nullptr
			);
		}
	}

	void VsmPageMarkingSystem::createPipeline() {
		VkPushConstantRange pushRange{};

		pushRange.stageFlags =
			VK_SHADER_STAGE_COMPUTE_BIT;

		pushRange.offset = 0;
		pushRange.size = sizeof(PushConstants);

		VkPipelineLayoutCreateInfo layoutInfo{};

		layoutInfo.sType =
			VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO;

		layoutInfo.setLayoutCount = 1;

		const VkDescriptorSetLayout setLayout =
			descriptorSetLayout->getDescriptorSetLayout();

		layoutInfo.pSetLayouts = &setLayout;
		layoutInfo.pushConstantRangeCount = 1;
		layoutInfo.pPushConstantRanges = &pushRange;

		if (vkCreatePipelineLayout(
			device.device(),
			&layoutInfo,
			nullptr,
			&pipelineLayout
		) != VK_SUCCESS) {
			throw std::runtime_error(
				"failed to create vsm page-marking pipeline layout"
			);
		}

		const auto code =
			readSpirv("shaders/vsm_page_marking.comp.spv");

		VkShaderModuleCreateInfo moduleInfo{};

		moduleInfo.sType =
			VK_STRUCTURE_TYPE_SHADER_MODULE_CREATE_INFO;

		moduleInfo.codeSize = code.size();

		moduleInfo.pCode =
			reinterpret_cast<const uint32_t*>(code.data());

		VkShaderModule shaderModule = VK_NULL_HANDLE;

		if (vkCreateShaderModule(
			device.device(),
			&moduleInfo,
			nullptr,
			&shaderModule
		) != VK_SUCCESS) {
			throw std::runtime_error(
				"failed to create VSM page-marking shader module"
			);
		}

		VkPipelineShaderStageCreateInfo stage{};

		stage.sType =
			VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO;

		stage.stage = VK_SHADER_STAGE_COMPUTE_BIT;

		stage.module = shaderModule;

		stage.pName = "main";

		VkComputePipelineCreateInfo pipelineInfo{};

		pipelineInfo.sType =
			VK_STRUCTURE_TYPE_COMPUTE_PIPELINE_CREATE_INFO;

		pipelineInfo.stage = stage;

		pipelineInfo.layout = pipelineLayout;

		const VkResult result =
			vkCreateComputePipelines(
				device.device(),
				VK_NULL_HANDLE,
				1,
				&pipelineInfo,
				nullptr,
				&pipeline
			);

		vkDestroyShaderModule(
			device.device(),
			shaderModule,
			nullptr
		);

		if (result != VK_SUCCESS) {
			throw std::runtime_error(
				"failed to create VSM page-marking compute pipeline"
			);
		}
	}

	void VsmPageMarkingSystem::mark(
		VkCommandBuffer commandBuffer,
		VkImageView depthImageView,
		VkSampler depthSampler,
		VkExtent2D depthExtent,
		const glm::mat4& inverseViewProjection,
		const glm::mat4& lightViewProjection,
		uint32_t frameIndex
	) {
		if (frameIndex >= RaptorSwapChain::MAX_FRAMES_IN_FLIGHT) {
			throw std::runtime_error(
				"VSM page-marking frameIndex out of range"
			);
		}

		if (depthImageView == VK_NULL_HANDLE ||
			depthSampler == VK_NULL_HANDLE ||
			depthExtent.width == 0 ||
			depthExtent.height == 0) {

			throw std::runtime_error(
				"Invalid G-buffer depth input for vsm page marking"
			);
		}

		VkDescriptorImageInfo imageInfo{};

		imageInfo.sampler = depthSampler;
		imageInfo.imageView = depthImageView;

		imageInfo.imageLayout =
			VK_IMAGE_LAYOUT_DEPTH_STENCIL_READ_ONLY_OPTIMAL;

		VkWriteDescriptorSet imageWrite{};

		imageWrite.sType =
			VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET;

		imageWrite.dstSet = descriptorSets[frameIndex];
		imageWrite.dstBinding = 0;
		imageWrite.descriptorCount = 1;

		imageWrite.descriptorType =
			VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER;

		imageWrite.pImageInfo = &imageInfo;

		vkUpdateDescriptorSets(
			device.device(),
			1,
			&imageWrite,
			0,
			nullptr
		);

		const VkDeviceSize bufferSize =
			sizeof(uint32_t) * VIRTUAL_PAGE_TOTAL;

		VkBuffer requestBuffer =
			requestBuffers[frameIndex]->getBuffer();

		//clear GPU request buffer
		vkCmdFillBuffer(
			commandBuffer,
			requestBuffer,
			0,
			bufferSize,
			0u
		);

		VkBufferMemoryBarrier clearToCompute{};

		clearToCompute.sType =
			VK_STRUCTURE_TYPE_BUFFER_MEMORY_BARRIER;

		clearToCompute.srcAccessMask =
			VK_ACCESS_TRANSFER_WRITE_BIT;

		clearToCompute.dstAccessMask =
			VK_ACCESS_SHADER_READ_BIT |
			VK_ACCESS_SHADER_WRITE_BIT;

		clearToCompute.srcQueueFamilyIndex =
			VK_QUEUE_FAMILY_IGNORED;

		clearToCompute.dstQueueFamilyIndex =
			VK_QUEUE_FAMILY_IGNORED;


		clearToCompute.buffer = requestBuffer;
		clearToCompute.offset = 0;
		clearToCompute.size = bufferSize;

		vkCmdPipelineBarrier(
			commandBuffer,
			VK_PIPELINE_STAGE_TRANSFER_BIT,
			VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT,
			0,
			0, nullptr,
			1, &clearToCompute,
			0, nullptr
		);

		PushConstants constants{};

		constants.inverseViewProjection =
			inverseViewProjection;

		constants.lightViewProjection =
			lightViewProjection;

		vkCmdBindPipeline(
			commandBuffer,
			VK_PIPELINE_BIND_POINT_COMPUTE,
			pipeline
		);

		vkCmdBindDescriptorSets(
			commandBuffer,
			VK_PIPELINE_BIND_POINT_COMPUTE,
			pipelineLayout,
			0,
			1,
			&descriptorSets[frameIndex],
			0,
			nullptr
		);

		vkCmdPushConstants(
			commandBuffer,
			pipelineLayout,
			VK_SHADER_STAGE_COMPUTE_BIT,
			0,
			sizeof(PushConstants),
			&constants
		);

		constexpr uint32_t GROUP_SIZE = 8;

		vkCmdDispatch(
			commandBuffer,
			(depthExtent.width + GROUP_SIZE - 1) / GROUP_SIZE,
			(depthExtent.height + GROUP_SIZE - 1) / GROUP_SIZE,
			1
		);

		//compute writes must finish before the transfer reads
		VkBufferMemoryBarrier computeToTransfer{};

		computeToTransfer.sType =
			VK_STRUCTURE_TYPE_BUFFER_MEMORY_BARRIER;

		computeToTransfer.srcAccessMask =
			VK_ACCESS_SHADER_WRITE_BIT;

		computeToTransfer.dstAccessMask =
			VK_ACCESS_TRANSFER_READ_BIT;

		computeToTransfer.srcQueueFamilyIndex =
			VK_QUEUE_FAMILY_IGNORED;

		computeToTransfer.dstQueueFamilyIndex =
			VK_QUEUE_FAMILY_IGNORED;

		computeToTransfer.buffer = requestBuffer;
		computeToTransfer.offset = 0;
		computeToTransfer.size = bufferSize;

		vkCmdPipelineBarrier(
			commandBuffer,
			VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT,
			VK_PIPELINE_STAGE_TRANSFER_BIT,
			0,
			0, nullptr,
			1, &computeToTransfer,
			0, nullptr
		);

		//copy GPU requests into CPU readable staging memory
		VkBufferCopy copyRegion{};

		copyRegion.srcOffset = 0;
		copyRegion.dstOffset = 0;
		copyRegion.size = bufferSize;

		vkCmdCopyBuffer(
			commandBuffer,
			requestBuffer,
			readBackBuffers[frameIndex]->getBuffer(),
			1,
			&copyRegion
		);

		//make transfer writes visible to Host reads
		VkBufferMemoryBarrier transferToHost{};

		transferToHost.sType =
			VK_STRUCTURE_TYPE_BUFFER_MEMORY_BARRIER;

		transferToHost.srcAccessMask =
			VK_ACCESS_TRANSFER_WRITE_BIT;

		transferToHost.dstAccessMask =
			VK_ACCESS_HOST_READ_BIT;

		transferToHost.srcQueueFamilyIndex =
			VK_QUEUE_FAMILY_IGNORED;

		transferToHost.dstQueueFamilyIndex =
			VK_QUEUE_FAMILY_IGNORED;

		transferToHost.buffer =
			readBackBuffers[frameIndex]->getBuffer();

		transferToHost.offset = 0;
		transferToHost.size = bufferSize;

		vkCmdPipelineBarrier(
			commandBuffer,
			VK_PIPELINE_STAGE_TRANSFER_BIT,
			VK_PIPELINE_STAGE_HOST_BIT,
			0,
			0, nullptr,
			1, &transferToHost,
			0, nullptr
		);
	}

	std::vector<uint32_t>
		VsmPageMarkingSystem::readCompletedRequests(
			uint32_t frameIndex
		) const {
		if (frameIndex >= RaptorSwapChain::MAX_FRAMES_IN_FLIGHT) {
			throw std::runtime_error(
				"vsm readback frame is out of range"
			);
		}

		const auto* data =
			static_cast<const uint32_t*>(
				readBackBuffers[frameIndex]->getMappedMemory()
			);

		if (!data) {
			throw std::runtime_error(
				"VSM readback buffer is not mapped"
			);
		}

		return std::vector<uint32_t>(
			data,
			data + VIRTUAL_PAGE_TOTAL
		);
	}

	VkBuffer VsmPageMarkingSystem::getRequestBuffer(
		uint32_t frameIndex
	) const {
		if (frameIndex >= RaptorSwapChain::MAX_FRAMES_IN_FLIGHT) {
			throw std::runtime_error(
				"VSM page marking frame index out of range"
			);
		}

		return requestBuffers[frameIndex]->getBuffer();
	}
} // namespace