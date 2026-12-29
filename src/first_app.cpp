#include "first_app.hpp"

// My libs
#include "keyboard_movement_controller.hpp"
#include "rap_camera.hpp"
#include "systems/simple_render_system.hpp"
#include "systems/point_light_system.hpp"
#include "systems/deferred_lighting_system.hpp"
#include "systems/virtual_shadow_map_system.hpp"
#include "systems/vsm_page_marking_system.hpp"
#include "systems/directional_shadow_system.hpp"
#include "systems/skybox_system.hpp"
#include "rap_window.hpp"
#include "buffers/rap_buffer.hpp"
#include "rap_image.hpp"
#include "systems/panorama_to_cubemap_system.hpp"
#include "rap_cubemap_loader.hpp"

// GLM
#define GLM_FORCE_RADIANS
#define GLM_FORCE_DEPTH_ZERO_TO_ONE

#include <glm/glm.hpp>
#include <glm/gtc/constants.hpp>

// Std
#include <array>
#include <cassert>
#include <stdexcept>
#include <chrono>
#include <numeric>
#include <memory>
#include <vector>
#include <iostream>
#include <filesystem>

//other
#include <stb_image.h>

namespace rap {

    static std::array<std::vector<unsigned char>, 6> loadCubemapFaces(
        const std::filesystem::path& folder,
        uint32_t& faceSize
    ) {
        constexpr std::array<const char*, 6> filenames{
            "pos_x.png",
            "neg_x.png",
            "pos_y.png",
            "neg_y.png",
            "pos_z.png",
            "neg_z.png"
        };

        std::array<std::vector<unsigned char>, 6> faces;

        faceSize = 0;

        for (size_t i = 0; i < filenames.size(); i++) {
            const auto path = folder / filenames[i];

            int width = 0;
            int height = 0;
            int channels = 0;

            std::unique_ptr<stbi_uc, decltype(&stbi_image_free)> loadedFace{
                stbi_load(
                    path.string().c_str(),
                    &width,
                    &height,
                    &channels,
                    STBI_rgb_alpha
                ),
                stbi_image_free
            };

            if (!loadedFace) {
                throw std::runtime_error("Failed to load cubemap face: " + path.string() + " - " + stbi_failure_reason());
            }

            if (width != height) {
                throw std::runtime_error("cubemap faces must be a square " + path.string());
            }

            if (i == 0) {
                faceSize = static_cast<uint32_t>(width);
            }
            else if (width != static_cast<int>(faceSize) ||
                height != static_cast<int>(faceSize)) {
                throw std::runtime_error("all cubemap faces must have identical dimensions");
            }

            const size_t pixelCount =
                static_cast<size_t>(width) * height * 4;

            faces[i].assign(
                loadedFace.get(),
                loadedFace.get() + pixelCount
            );
        }

        return faces;
    }

    RaptorFirstApp::RaptorFirstApp() {
        textureSetLayout = RaptorDescriptorSetLayout::Builder{ device }
            .addBinding(
                0,
                VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER,
                VK_SHADER_STAGE_FRAGMENT_BIT
            )
            .build();

        globalSetLayout = RaptorDescriptorSetLayout::Builder{ device }
            .addBinding(
                0,
                VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER,
                VK_SHADER_STAGE_ALL_GRAPHICS
            )
            .build();

        globalPool = RaptorDescriptorPool::Builder{ device }
            .addPoolSize(
                VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER,
                RaptorSwapChain::MAX_FRAMES_IN_FLIGHT
            )
            .setMaxSets(RaptorSwapChain::MAX_FRAMES_IN_FLIGHT)
            .build();

        texturePool = RaptorDescriptorPool::Builder{ device }
            .addPoolSize(
                VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER,
                1000
            )
            .setMaxSets(1000)
            .build();

        const std::vector<unsigned char> whitePixel{
            255, 255, 255, 255
        };

        defaultTexture = std::make_unique<RaptorImage>(
            device,
            VkExtent2D{ 1, 1 },
            VK_FORMAT_R8G8B8A8_SRGB,
            VK_IMAGE_ASPECT_COLOR_BIT,
            whitePixel
        );

        VkDescriptorImageInfo imageInfo{};
        imageInfo.sampler = defaultTexture->getSampler();
        imageInfo.imageView = defaultTexture->getImageView();
        imageInfo.imageLayout =
            VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL;

        RaptorDescriptorWriter textureWriter{
            *textureSetLayout,
            *texturePool
        };

        textureWriter.writeImage(0, &imageInfo);

        if (!textureWriter.build(defaultTextureDescriptorSet)) {
            throw std::runtime_error(
                "failed to create default texture descriptor set!"
            );
        }

        //Select skybox type
        constexpr SkyboxType skyboxType = SkyboxType::CUBE_COMBINED;

        switch (skyboxType) {

        case SkyboxType::CUBE_SEPERATE: {
            uint32_t faceSize = 0;

            auto faces = loadCubemapFaces(
                "textures/skybox/my-cubemap",
                faceSize
            );

            cubemap = std::make_unique<RaptorCubeMap>(
                device,
                faceSize
            );

            cubemap->uploadFaces(faces);
            break;
        }

        case SkyboxType::CUBE_COMBINED: {

            cubemap = RaptorCubeMapLoader::loadHorizontalCross(
                device,
                "textures/skybox/epic.png"
            );

            break;
        }

        case SkyboxType::PANORAMA: {
            cubemap = std::make_unique<RaptorCubeMap>(
                device,
                1024
            );

            //load
            int panoramaWidth = 0;
            int panoramaHeight = 0;
            int panoramaChannels = 0;

            std::unique_ptr<stbi_uc, decltype(&stbi_image_free)> loadedPanorama{
                stbi_load(
                    "textures/skybox/good-one.jpg",
                    &panoramaWidth,
                    &panoramaHeight,
                    &panoramaChannels,
                    STBI_rgb_alpha
                ),
                stbi_image_free
            };

            if (!loadedPanorama) {
                throw std::runtime_error(
                    std::string("failed to load panorama: ") +
                    stbi_failure_reason()
                );
            }

            const size_t pixelCount =
                static_cast<size_t>(panoramaWidth) *
                static_cast<size_t>(panoramaHeight) * 4;

            std::vector<unsigned char> panoramaPixels(
                loadedPanorama.get(),
                loadedPanorama.get() + pixelCount
            );

            RaptorImage panorama{
                device,
                VkExtent2D{
                    static_cast<uint32_t>(panoramaWidth),
                    static_cast<uint32_t>(panoramaHeight)
                },
                VK_FORMAT_R8G8B8A8_SRGB,
                VK_IMAGE_ASPECT_COLOR_BIT,
                panoramaPixels
            };

            //convert panorama to cubemap
            PanoramaToCubeMapSystem panoramaConverter{ device };
            panoramaConverter.convert(panorama, *cubemap);

            break;
        }
        }

        //create the cubemap descriptor
        VkDescriptorImageInfo cubemapInfo{};

        cubemapInfo.sampler = cubemap->getSampler();
        cubemapInfo.imageView = cubemap->getImageView();
        cubemapInfo.imageLayout =
            VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL;

        RaptorDescriptorWriter cubemapWriter{
            *textureSetLayout,
            *texturePool
        };

        cubemapWriter.writeImage(0, &cubemapInfo);

        if (!cubemapWriter.build(cubemapDescriptorSet)) {
            throw std::runtime_error(
                "failed to create cubemap descriptor set"
            );
        }

        loadGameObjects();
    }

    RaptorFirstApp::~RaptorFirstApp() {}

    void RaptorFirstApp::run() {



        std::cout << "running raptor version: " << VERSION << std::endl;

        // One uniform buffer per frame in flight.
        std::vector<std::unique_ptr<RapBuffer>> uboBuffers(
            RaptorSwapChain::MAX_FRAMES_IN_FLIGHT
        );

        for (size_t i = 0; i < uboBuffers.size(); ++i) {
            uboBuffers[i] = std::make_unique<RapBuffer>(
                device,
                sizeof(GlobalUbo),
                1,
                VK_BUFFER_USAGE_UNIFORM_BUFFER_BIT,
                VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT |
                VK_MEMORY_PROPERTY_HOST_COHERENT_BIT
            );

            uboBuffers[i]->map();
        }

        // Allocate the global descriptor sets.
        std::vector<VkDescriptorSet> globalDescriptorSets(
            RaptorSwapChain::MAX_FRAMES_IN_FLIGHT
        );

        for (size_t i = 0; i < globalDescriptorSets.size(); ++i) {
            auto bufferInfo = uboBuffers[i]->descriptorInfo();

            RaptorDescriptorWriter writer{
                *globalSetLayout,
                *globalPool
            };

            writer.writeBuffer(0, &bufferInfo);
            writer.build(globalDescriptorSets[i]);
        }

        // Sun first: every frame gets its own depth map so overlapping frames
        // never write/read the same shadow image at the same time.
        DirectionalShadowSystem directionalShadowSystem{ device };
        VirtualShadowMapSystem virtualShadowMapSystem{ device };
        VsmPageMarkingSystem vsmPageMarkingSystem{ device };

        // Geometry pass: writes albedo, normal, and depth.
        SimpleRenderSystem simpleRenderSystem{
            device,
            rapRenderer.getGeometryRenderPass(),
            globalSetLayout->getDescriptorSetLayout(),
            textureSetLayout->getDescriptorSetLayout()
        };

        // Point-light system remains available for future lights.
        PointLightSystem pointLightSystem{
            device,
            rapRenderer.getSwapChainRenderPass(),
            globalSetLayout->getDescriptorSetLayout()
        };

        // Deferred pass: shades the G-buffer into the swapchain.
        DeferredLightingSystem deferredLightingSystem{
            device,
            rapRenderer.getSwapChainRenderPass(),
            globalSetLayout->getDescriptorSetLayout()
        };

        // Procedural skybox is a separate pass in the same swapchain render pass.
        SkyboxSystem skyboxSystem{
            device,
            rapRenderer.getSwapChainRenderPass(),
            globalSetLayout->getDescriptorSetLayout(),
            textureSetLayout->getDescriptorSetLayout()
        };

        RaptorCamera camera{};

        auto viewerObject = RaptorGameObject::createGameObject();

        viewerObject.transform.translation = {
            0.f, 0.f, -2.5f
        };

        viewerObject.transform.rotation = {
            0.f, 0.f, 0.f
        };

        KeyboardMovementController cameraController{};

        auto currentTime =
            std::chrono::high_resolution_clock::now();
        const auto startTime = currentTime;

        while (!window.shouldClose()) {
            glfwPollEvents();

            if (glfwGetKey(
                window.getGLFWwindow(),
                GLFW_KEY_ESCAPE
            ) == GLFW_PRESS) {
                glfwSetWindowShouldClose(
                    window.getGLFWwindow(),
                    GLFW_TRUE
                );
            }

            auto newTime =
                std::chrono::high_resolution_clock::now();

            float frameTime =
                std::chrono::duration<float>(
                    newTime - currentTime
                ).count();

            currentTime = newTime;

            frameTime = glm::min(frameTime, MAX_FRAME_TIME);

            // Camera movement.
            cameraController.moveInPlaneXZ(
                window.getGLFWwindow(),
                frameTime,
                viewerObject
            );

            camera.setViewYXZ(
                viewerObject.transform.translation,
                viewerObject.transform.rotation
            );

            // Camera projection.
            const float aspect = rapRenderer.getAspectRatio();

            camera.setPerspectiveProjection(
                glm::radians(80.f),
                aspect,
                0.1f,
                100.f
            );

            if (auto commandBuffer = rapRenderer.beginFrame()) {

                const int frameIndex =
                    rapRenderer.getFrameIndex();

                assert(frameIndex >= 0);
                assert(
                    static_cast<size_t>(frameIndex) <
                    uboBuffers.size()
                );

                const auto completedVsmRequests =
                    vsmPageMarkingSystem.readCompletedRequests(
                        static_cast<uint32_t>(frameIndex)
                    );

                FrameInfo frameInfo{
                    frameIndex,
                    frameTime,
                    commandBuffer,
                    camera,
                    globalDescriptorSets[frameIndex],
                    gameObjects
                };

                // Update the global UBO.
                GlobalUbo ubo{};

                ubo.projection = camera.getProjection();
                ubo.view = camera.getView();
                ubo.inverseView = camera.getInverseView();

                // Directional light.
                // This direction represents the direction the
                // light rays travel, not the direction toward
                // the light source.
                ubo.directionalLightDirection = glm::vec4(
                    glm::normalize(
                        glm::vec3(-0.5f, -1.f, -0.3f)
                    ),
                    0.f
                );

                // RGB = light color, W = intensity.
                ubo.directionalLightColor = {
                    1.f, 1.f, 1.f, 1.f
                };
                ubo.directionalLightViewProjection =
                    DirectionalShadowSystem::makeLightSpaceMatrix(
                        glm::vec3(ubo.directionalLightDirection));

                // Ambient illumination.
                ubo.ambientLightColor = {
                    1.f, 1.f, 1.f, 0.01f
                };

                // No point-light objects are created anymore.
                // The system still updates the UBO, so adding
                // point lights later requires no redesign.
                pointLightSystem.update(frameInfo, ubo);

                uboBuffers[frameIndex]->writeToBuffer(&ubo);

                // PASS 0: render the scene from the sun's point of view.

                directionalShadowSystem.render(
                    frameInfo,
                    ubo.directionalLightViewProjection);

                // PASS 1: render camera-visible geometry first.
            // The VSM receiver-marking compute pass needs this frame's depth.
                rapRenderer.beginGeometryPass(commandBuffer);
                simpleRenderSystem.renderGameObjects(frameInfo);
                rapRenderer.endGeometryPass(commandBuffer);

                // PASS 1.5: mark virtual shadow pages touched by visible receivers.
                vsmPageMarkingSystem.mark(
                    commandBuffer,
                    rapRenderer.getCurrentGeometryBuffer().getDepthImageView(),
                    rapRenderer.getCurrentGeometryBuffer().getDepthSampler(),
                    rapRenderer.getCurrentGeometryBuffer().getExtent(),
                    glm::inverse(ubo.projection * ubo.view),
                    ubo.directionalLightViewProjection,
                    static_cast<uint32_t>(frameIndex)
                );

                // PASS 2: current CPU allocator still runs as a reference path.
                virtualShadowMapSystem.render(
                    frameInfo,
                    ubo.directionalLightViewProjection,
                    completedVsmRequests
                );

                std::cout << "VSM allocated page count: "
                    << virtualShadowMapSystem.getAllocatedPageCount()
                    << '\n';

                virtualShadowMapSystem.uploadPageTable(commandBuffer);

                // Update this frame's G-buffer + shadow-map descriptors.
                deferredLightingSystem.updateDescriptorSet(
                    frameIndex,
                    rapRenderer.getCurrentGeometryBuffer(),
                    directionalShadowSystem.getDescriptorInfo(frameIndex),
                    virtualShadowMapSystem
                );

                // Bind this frame's G-buffer depth image to the
                // point-light fragment shader.
                pointLightSystem.updateDepthDescriptorSet(
                    static_cast<uint32_t>(frameIndex),
                    rapRenderer
                    .getCurrentGeometryBuffer()
                    .getDepthImageView()
                );

                // PASS 3:
                // Draw the procedural sky first, then shade only pixels that
                // contain geometry in the G-buffer.
                rapRenderer.beginSwapChainRenderPass(commandBuffer);

                const float elapsedTime =
                    std::chrono::duration<float>(newTime - startTime).count();

                skyboxSystem.render(
                    frameInfo,
                    cubemapDescriptorSet,
                    elapsedTime);

                deferredLightingSystem.render(frameInfo);

                // This renders nothing while there are no point lights.
                pointLightSystem.render(frameInfo);

                rapRenderer.endSwapChainRenderPass(commandBuffer);

                rapRenderer.endFrame();
            }
        }

        vkDeviceWaitIdle(device.device());
    }

    // Makes one descriptor set (set 1: sampler2D) for every texture
    // loaded from the model. Index i == the model's texture i.
    std::vector<VkDescriptorSet> RaptorFirstApp::createTextureDescriptorSets(
        const RaptorModel& model) {

        std::vector<VkDescriptorSet> sets(model.getTextureCount());

        for (size_t i = 0; i < sets.size(); ++i) {
            VkDescriptorImageInfo imageInfo =
                model.getTextureDescriptorInfo(i);

            RaptorDescriptorWriter writer{
                *textureSetLayout,
                *texturePool
            };

            writer.writeImage(0, &imageInfo);

            if (!writer.build(sets[i])) {
                throw std::runtime_error(
                    "failed to create descriptor set for model texture "
                    + std::to_string(i)
                );
            }
        }

        return sets;
    }

    void RaptorFirstApp::loadGameObjects() {
        //vase
        std::shared_ptr<RaptorModel> vaseModel =
            RaptorModel::createModelFromFile(
                device,
                "models/smooth_vase.glb"
            );

        auto vase = RaptorGameObject::createGameObject();

        vase.model = vaseModel;

        vase.transform.translation = { 0.f, 0.f, 0.f };

        // The GLB node carries a +90 degree X rotation. Cancel it here:
        // the vase's long axis is Y in Raptor's world, where gravity lives.
        // tiny vase, huge paperwork.
        vase.transform.rotation = {
            -glm::half_pi<float>(), 0.f, 0.f
        };

        vase.transform.scale = glm::vec3{ -1.f };

        vase.color = { 1.f, 1.f, 1.f };

        vase.defaultTextureDescriptorSet = defaultTextureDescriptorSet;
        vase.textureDescriptorSets = createTextureDescriptorSets(*vaseModel);

        gameObjects.emplace(
            vase.getId(),
            std::move(vase)
        );

        // Ground floor.
        std::shared_ptr<RaptorModel> floorModel =
            RaptorModel::createModelFromFile(
                device,
                "models/plane.glb"
            );

        auto floor = RaptorGameObject::createGameObject();

        floor.model = floorModel;

        // The vase's lowest source vertex is about Y = -0.4015.
        // Put the floor just underneath it instead of above the vase.
        floor.transform.translation = {
            0.f, -0.402f, -0.5f
        };

        floor.transform.scale =
            glm::vec3{ 3.f, 1.f, 3.f };

        floor.color = { 1.f, 1.f, 1.f };

        floor.defaultTextureDescriptorSet = defaultTextureDescriptorSet;
        floor.textureDescriptorSets = createTextureDescriptorSets(*floorModel);

        gameObjects.emplace(
            floor.getId(),
            std::move(floor)
        );

        // No point-light objects are created here.
        // The point-light system and shader remain available
        // for future use.
    }

} // namespace rap

namespace {
    [[gnu::used]]
    constexpr char copyrightNotice[] =
        "Raptor Engine | Copyright (c) 2026 Doper-official. if not credited according to liscence at https://github.com/Doper-official/Raptor . this is STOLEN and please submit them to include a credits. if not included, action will be taken";
}