
#version 450

layout(location = 0) in vec2 fragUV;
layout(location = 0) out vec4 outColor;

layout(set = 1, binding = 4, r32ui) uniform readonly uimage2D virtualPageTable;

const int MAX_LIGHTS = 10;

struct PointLight {
  vec4 position;
  vec4 color;
};

layout(std140, set = 0, binding = 0) uniform GlobalUbo {
  mat4 projection;
  mat4 view;
  mat4 inverseView;
  mat4 directionalLightViewProjection;

  vec4 ambientLightColor;
  vec4 directionalLightDirection;
  vec4 directionalLightColor;

  PointLight pointLights[MAX_LIGHTS];
  int numLights;
}
ubo;

layout(set = 1, binding = 0) uniform sampler2D albedoSampler;
layout(set = 1, binding = 1) uniform sampler2D normalSampler;
layout(set = 1, binding = 2) uniform sampler2D depthSampler;
layout(set = 1, binding = 3) uniform sampler2DShadow directionalShadowSampler;
layout(set = 1, binding = 5) uniform sampler2D vsmDepthAtlas;

// Regular directional shadow map.
float calculateDirectionalShadow(vec3 worldPos, vec3 normal, vec3 lightDir) {
  vec4 lightClip = ubo.directionalLightViewProjection * vec4(worldPos, 1.0);

  if (lightClip.w <= 0.0) {
    return 0.0;
  }

  vec3 lightNdc = lightClip.xyz / lightClip.w;
  vec2 shadowUV = lightNdc.xy * 0.5 + 0.5;

  if (lightNdc.z < 0.0 || lightNdc.z > 1.0 ||
      any(lessThan(shadowUV, vec2(0.0))) ||
      any(greaterThan(shadowUV, vec2(1.0)))) {
    return 0.0;
  }

  float nDotL = max(dot(normal, lightDir), 0.0);

  float bias = max(0.0012 * (1.0 - nDotL), 0.00025);

  float shadowVisibility =
      texture(directionalShadowSampler, vec3(shadowUV, lightNdc.z - bias));

  return 1.0 - shadowVisibility;
}

// Virtual Shadow Map.
float calculateVsmShadow(vec3 worldPos, vec3 normal, vec3 lightDir) {
  vec4 lightClip = ubo.directionalLightViewProjection * vec4(worldPos, 1.0);

  if (lightClip.w <= 0.0) {
    return 0.0;
  }

  vec3 lightNdc = lightClip.xyz / lightClip.w;
  vec2 shadowUV = lightNdc.xy * 0.5 + 0.5;

  if (lightNdc.z < 0.0 || lightNdc.z > 1.0 ||
      any(lessThan(shadowUV, vec2(0.0))) ||
      any(greaterThan(shadowUV, vec2(1.0)))) {
    return 0.0;
  }

  const float VIRTUAL_PAGE_COUNT = 128.0;
  const float PAGE_SIZE = 128.0;
  const float ATLAS_SIZE = 4096.0;

  // Match the Y orientation used by the page-marking shader.
  vec2 virtualUV = vec2(shadowUV.x, 1.0 - shadowUV.y);

  vec2 pagePosition = virtualUV * VIRTUAL_PAGE_COUNT;

  ivec2 virtualPage = ivec2(floor(pagePosition));

  virtualPage = clamp(virtualPage, ivec2(0), ivec2(127));

  // Fetch physical page index.
  uint physicalPage = imageLoad(virtualPageTable, virtualPage).r;

  if (physicalPage == 0xFFFFFFFFu) {
    return 0.0;
  }

  // Decode physical atlas coordinates.
  vec2 physicalPageCoord = vec2(physicalPage % 32u, physicalPage / 32u);

  // Position inside virtual page.
  vec2 localUV = fract(pagePosition);

  // Convert to physical atlas UV.
  vec2 atlasTexel =
      physicalPageCoord * PAGE_SIZE + localUV * PAGE_SIZE + vec2(0.5);

  vec2 atlasUV = atlasTexel / ATLAS_SIZE;

  // Read stored depth.
  float storeDepth = texture(vsmDepthAtlas, atlasUV).r;

  float nDotL = max(dot(normal, lightDir), 0.0);

  float bias = max(0.0012 * (1.0 - nDotL), 0.00025);

  return lightNdc.z - bias > storeDepth ? 1.0 : 0.0;
}

void main() {

  vec2 uv = fragUV;

  float depth = texture(depthSampler, uv).r;

  if (depth >= 0.999999) {
    discard;
  }

  vec3 albedo = texture(albedoSampler, uv).rgb;

  vec3 normal = normalize(texture(normalSampler, uv).xyz);

  // Reconstruct world position.
  vec4 clipPosition = vec4(uv * 2.0 - 1.0, depth, 1.0);

  vec4 viewPosition = inverse(ubo.projection) * clipPosition;

  viewPosition /= viewPosition.w;

  vec3 worldPos = (ubo.inverseView * viewPosition).xyz;

  vec3 viewDir = normalize(ubo.inverseView[3].xyz - worldPos);

  // Ambient illumination.
  vec3 lighting = ubo.ambientLightColor.rgb * ubo.ambientLightColor.w * albedo;

  // Direction toward the sun.
  vec3 lightDir = normalize(-ubo.directionalLightDirection.xyz);

  vec3 directionalColor =
      ubo.directionalLightColor.rgb * ubo.directionalLightColor.w;

  // Directional diffuse.
  float diffuseFactor = max(dot(normal, lightDir), 0.0);

  // Use VSM instead of the regular shadow map.
  float shadow = diffuseFactor > 0.0
                     ? calculateVsmShadow(worldPos, normal, lightDir)
                     : 0.0;

  float visibility = 1.0 - shadow;

  vec3 diffuseLight = diffuseFactor * albedo * directionalColor * visibility;

  // Directional specular.
  float specularFactor = 0.0;

  if (diffuseFactor > 0.0) {

    vec3 halfwayDir = normalize(lightDir + viewDir);

    specularFactor = pow(max(dot(normal, halfwayDir), 0.0), 32.0);
  }

  vec3 specularLight = specularFactor * directionalColor * visibility;

  lighting += diffuseLight + specularLight;

  // Point lights.
  int lightCount = clamp(ubo.numLights, 0, MAX_LIGHTS);

  for (int i = 0; i < lightCount; ++i) {

    PointLight light = ubo.pointLights[i];

    vec3 toLight = light.position.xyz - worldPos;

    float distanceToLight = length(toLight);

    if (distanceToLight <= 0.0001) {
      continue;
    }

    vec3 pointLightDir = toLight / distanceToLight;

    float pointDiffuseFactor = max(dot(normal, pointLightDir), 0.0);

    float pointSpecularFactor = 0.0;

    if (pointDiffuseFactor > 0.0) {

      vec3 halfwayDir = normalize(pointLightDir + viewDir);

      pointSpecularFactor = pow(max(dot(normal, halfwayDir), 0.0), 32.0);
    }

    float attenuation = 1.0 / max(distanceToLight * distanceToLight, 0.01);

    vec3 pointLightColor = light.color.rgb * light.color.w * attenuation;

    lighting += pointDiffuseFactor * albedo * pointLightColor;

    lighting += pointSpecularFactor * pointLightColor;
  }

  outColor = vec4(lighting, 1.0);
}
