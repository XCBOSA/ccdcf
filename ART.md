# Tide Relay / Stormdeck 美术资源

所有场景、角色、装备和界面几何由本项目生成。下列两张运行纹理由 ImageGen 为本项目生成；不来自第三方游戏，也不是验收截图。

- `Contents/Assets/sky.rgb`：2048 × 680；白昼上半球，天空与海面反射共用。贴图真实海平线在约 92.7% 处；抬头按仰角采样，并在天顶平滑消除经度极点。SHA-256 `9b068ee110036c7879889fd8b78e75d3178a84d0ab80e4e2728c9e1c61c14677`。
- `Contents/Assets/surfaces.rgb`：1024 × 1024；自左上顺序排列防滑钢板、涂装钢板、织物、裸钢四种材质。SHA-256 `8e006ef16511278f85ae9d9e808b1b3bd466fe4f2f3a4a1fa590b42e035f4ccc`。

文件是无头部、按行存储的 8 位 sRGB 三通道数据，在游戏初始化时读取并上传一次。重打包使用 `sh scripts/pack-textures.sh sky.png surfaces.png path/to/new-output`，需要 ImageMagick；实际游戏不依赖打包工具。

## 生成提示词

### 天空

```text
Use case: photorealistic-natural
Asset type: original real-time-game sky and ocean lighting map, upper hemisphere cylindrical panorama sampled from zenith to marine horizon, not a game screenshot.
Subject: clear mid-afternoon maritime light over the North Atlantic. Genuine daylight white balance: pale blue-gray toward the horizon and a naturally deeper, desaturated royal blue overhead. Discrete airy, mostly white cumulus and soft cirrus concentrated below 55 degrees elevation; clouds are illuminated in neutral white with soft gray-blue undersides. No yellow, orange, pink, sunset, storm, or intense stylized grading.
Projection: very wide landscape with a full 360 degrees of azimuth, no letterboxing. The geometric marine horizon is exactly level and at exactly 88 percent of the image height. Top ~18 percent is the zenith area and must be a calm low-contrast blue, no clouds cut by upper edge. There is some clouds-height variety above the horizon, but blue sky is predominant. At both left and right edges colors blend into matching, simple blue tones with no cloud touching the seams. Sea at the very bottom is far away, calm and slate blue. Soft sunlight from the left third of the image, no drawn solar disc and no lens effects.
Constraints: no visible foreground, coast, boats, mountains, buildings, people, text, logos, framing, lens flare or watermark. Render natural daylight with crisp but unexaggerated details.
```

### 环境材质

```text
Use case: photorealistic-natural
Asset type: one square production material atlas for an original 3D marine industrial arena, four perfectly equal quadrants in a precise 2x2 grid with cuts at 50% x and 50% y, fill to the outer edge. Each quadrant is a straight-on orthographic flat base-color photographic scan of a material, suitable for repeating inside its own quadrant. No margins, no captions, no dividing lines, no perspectives, no stray objects.
Top left: weathered charcoal grey non-slip industrial steel deck, dense orderly raised diamond checkering, thin pale salt deposits in recesses, scuffed polished tops, fine oxidized patches, restrained near-neutral mid-grey variation, repeating scale, no glossy puddle.
Top right: desaturated graphite-grey painted ship steel panels, grungy fine pitting, short subtle worn scratches, intermittent small primer and iron oxidation patches, sponge mottling, no broad seams, no protrusions, no large focal scratches. The game will procedurally tint this swatch.
Bottom left: dark grey woven ballistic nylon composite, macro plain-weave fibers with fine cordura texture, restrained real wear in creases but fully flat, no seams, no holes, neutral grey.
Bottom right: real bare brushed gunmetal with faint tight directional abrasion and thin pale machined scratch threads, cold neutral grey, flat and even, weighty slightly oxidized industrial steel. No recognizable objects.
Lighting: uniform diffuse cross-polarized scanner illumination, no shadows or baked highlights or camera vignette. Make all four swatches crisp, neutral in chroma and mid-value; natural gritty microstructure suitable for a real game, not vector art, not miniature, not painterly. No text, logos, or watermarks.
```
