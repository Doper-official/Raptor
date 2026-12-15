#pragma once

//my libs
#include "rap_device.hpp"
#include "rap_descriptors.hpp"
#include "buffers/rap_buffer.hpp"
#include "rap_swap_chain.hpp"

//glm
#include <glm/glm.hpp>

//std
#include <array>
#include <cstdint>
#include <memory>
#include <vector>

namespace rap {

	class VsmPageMarkingSystem {
	public:
		static constexpr uint32_t VIRTUAL_PAGE_COUNT = 128;
		static constexpr uint32_t VIRTUAL_PAGE_TOTAL =
			VIRTUAL_PAGE_COUNT * VIRTUAL_PAGE_COUNT;

		explicit VsmPageMarkingSystem(RaptorDevice& device);
		~VsmPageMarkingSystem();

		VsmPageMarkingSystem(const VsmPageMarkingSystem&) = delete;
		VsmPageMarkingSystem& operator=(const VsmPageMarkingSystem&) = delete;

		void mark(
			VkCommandBuffer commandBuffer,
			VkImageView imageView,
			VkSampler depthSampler,
			VkExtent2D depthExtent,
			const glm::mat4& inverseViewProjection,
			const glm::mat4& lightViewProjection,
			uint32_t frameIndex
		);

		//read the completed result from a previously submitted frame
		//the frame's GPU fence must have signalled before calling this
		std::vector<uint32_t> readCompletedRequests(
			uint32_t frameIndex
		) const;

		VkBuffer getRequestsBuffer(uint32_t frameIndex) const;

	private:
		struct PushConstants {
			glm::mat4 inverseViewProjection{ 1.f };
			glm::mat4 lightViewProjection{ 1.f };
		};

		static_assert(sizeof(PushConstants) == 128);

		void createBuffers();
		void createDescriptors();
		void createPipeline();

		RaptorDevice& device;

		std::array<
			std::unique_ptr<RapBuffer>,
			RaptorSwapChain::MAX_FRAMES_IN_FLIGHT
		> requestBuffers{};

		//host visible buffers recieving GPU request data
		std::array<
			std::unique_ptr<RapBuffer>,
			RaptorSwapChain::MAX_FRAMES_IN_FLIGHT
		> readBackBuffers{};

		std::unique_ptr<RaptorDescriptorSetLayout> descriptorSetLayout;
		std::unique_ptr<RaptorDescriptorPool> descriptorPool;

		std::array<
			VkDescriptorSet,
			RaptorSwapChain::MAX_FRAMES_IN_FLIGHT
		> descriptorSets{};

		VkPipelineLayout pipelineLayout = VK_NULL_HANDLE;
		VkPipeline pipeline = VK_NULL_HANDLE;
	};
} // namespace rap