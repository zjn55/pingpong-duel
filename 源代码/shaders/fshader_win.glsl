#version 330 core

// ---------------------------------------------------------------------------
// 片元着色器（球馆升级版）
//
// 在原来「Phong 点光源 + 纹理」的基础上加了四样东西：
//   1) 阴影贴图（PCF 5×5 软阴影）：主光源的漫反射 / 高光按阴影因子衰减
//   2) 多光源：球馆吊顶上一排排的灯，最多 16 盏点光源一起照亮场景
//   3) 地面平面反射：reflective == 1 的物体（紫色地胶）采样镜像场景，做出亮面地板的倒影
//   4) 距离雾：让远处一点点发灰，空间更有纵深
//
// 颜色 = 基色 ×（环境光 + 主光漫反射 × 阴影 + Σ 吊灯漫反射） + 高光 + 倒影
// ---------------------------------------------------------------------------
in vec3 worldPos;
in vec3 normalDir;
in vec2 texCoord;
in vec4 lightSpacePos;

uniform vec3 eye_position;		// 相机位置
uniform vec3 lightPos;			// 主光源位置
uniform vec3 lightColor;		// 主光源颜色
uniform vec3 ambientColor;		// 环境光颜色
uniform float lightConstant;	// 衰减常数项
uniform float lightLinear;		// 衰减一次项
uniform float lightQuadratic;	// 衰减二次项

uniform vec3 baseColor;			// 物体基色
uniform float specularStrength;	// 高光强度
uniform float shininess;		// 高光指数
uniform int useTexture;			// 1 = 使用纹理
uniform int useTexAlpha;		// 1 = 用纹理自带的 alpha（画「不透明的彩色字」时必须开）
uniform int unlit;				// 1 = 不参与光照（灯泡、发光灯面等自发光物体）
uniform sampler2D texture0;		// 纹理
uniform float alpha;			// 整体不透明度（1 = 不透明，击球范围球体用 0.3 之类的半透明）

// ---- 阴影贴图 ----
uniform sampler2D shadowMap;	// 阴影深度图（GL_TEXTURE1）
uniform int shadowOn;			// 1 = 采样阴影贴图（主绘制通道开，倒影通道也开着）
uniform float shadowTexel;		// 1.0 / 阴影贴图边长

// ---- 多光源（球馆吊灯）----
#define MAX_POINT_LIGHTS 16
uniform int ptCount;					// 当前启用的点光源个数
uniform vec3 ptPos[MAX_POINT_LIGHTS];	// 每盏灯的世界坐标
uniform vec3 ptColor[MAX_POINT_LIGHTS];	// 每盏灯的颜色（已含亮度）

// ---- 地面反射 ----
uniform int reflective;			// 1 = 这块物体要叠倒影（紫色地胶）
uniform sampler2D reflectionTex;	// 镜像场景（GL_TEXTURE2）
uniform vec2 screenSize;		// 当前帧缓冲宽高（把 gl_FragCoord 换成 0~1 的屏幕 UV）

// ---- 距离雾 ----
uniform vec3 fogColor;			// 雾的颜色
uniform float fogDensity;		// 雾的浓度（0 = 不要雾）

out vec4 fColor;

// ---------------------------------------------------------------------------
// 阴影贴图采样：5×5 PCF（Percentage Closer Filtering）
//   lp  —— 片元在光源裁剪空间的坐标（vshader 里算好传过来）
//   ndl —— N·L，用来按入射角做斜率偏移，避免自阴影条纹
// 返回 0~1 的受光比例：1 = 完全被照亮，0 = 在阴影里
// ---------------------------------------------------------------------------
float calcShadow(vec4 lp, float ndl)
{
	if (shadowOn == 0) return 1.0;

	vec3 proj = lp.xyz / lp.w;
	proj = proj * 0.5 + 0.5;				// NDC [-1,1] → 纹理坐标 [0,1]
	if (proj.z > 1.0 || proj.x < 0.0 || proj.x > 1.0 || proj.y < 0.0 || proj.y > 1.0)
		return 1.0;							// 不在阴影贴图范围内：当作没阴影

	float bias = max(0.0015 * (1.0 - ndl), 0.0004);
	float sum = 0.0;
	for (int x = -2; x <= 2; x++) {
		for (int y = -2; y <= 2; y++) {
			float d = texture(shadowMap, proj.xy + vec2(float(x), float(y)) * shadowTexel).r;
			sum += (proj.z - bias > d) ? 0.0 : 1.0;
		}
	}
	return sum / 25.0;
}

void main()
{
	// 计算基色
	vec3 albedo = baseColor;
	float texA = 1.0;
	if (useTexture == 1) {
		vec4 tx = texture2D(texture0, texCoord);
		albedo *= tx.rgb;
		if (useTexAlpha == 1) {
			texA = tx.a;
		}
	}

	// 自发光物体：不受光照、不采样阴影
	if (unlit == 1) {
		fColor = vec4(albedo, alpha * texA);
		return;
	}

	vec3 N = normalize(normalDir);
	vec3 V = normalize(eye_position - worldPos);

	// 双面光照：三角形绕序不一致时也能正常受光
	float ndv = dot(N, V);
	if (ndv < 0.0) { N = -N; ndv = -ndv; }

	vec3 color = ambientColor * albedo;

	// ---- 主光源（带阴影）----
	vec3 L = normalize(lightPos - worldPos);
	float ndl = max(dot(N, L), 0.0);
	vec3 H = normalize(L + V);
	float dist = length(lightPos - worldPos);
	float attenuation = 1.0 / (lightConstant + lightLinear * dist + lightQuadratic * dist * dist);
	float sh = calcShadow(lightSpacePos, ndl);

	color += lightColor * albedo * ndl * attenuation * sh;
	color += lightColor * specularStrength * pow(max(dot(N, H), 0.0), shininess) * attenuation * sh;

	// ---- 多光源：球馆吊顶的灯（不加阴影，按距离二次衰减 + 平滑收尾）----
	for (int i = 0; i < MAX_POINT_LIGHTS; i++) {
		if (i >= ptCount) break;
		vec3 pl = ptPos[i] - worldPos;
		float d = length(pl);
		vec3 ld = pl / max(d, 0.0001);
		float att = 1.0 / (1.0 + 0.10 * d + 0.020 * d * d);
		float win = clamp(1.0 - d / 14.0, 0.0, 1.0);
		att *= win * win;
		float diff = max(dot(N, ld), 0.0);
		color += ptColor[i] * albedo * diff * att;
		// 吊灯在漆面 / 球台上的高光点
		vec3 hv = normalize(ld + V);
		color += ptColor[i] * specularStrength * 0.5 * pow(max(dot(N, hv), 0.0), shininess) * att;
	}

	// ---- 距离雾：远处逐渐融进雾色，空间有纵深 ----
	if (fogDensity > 0.0) {
		float vd = length(eye_position - worldPos);
		float fogF = 1.0 - exp(-fogDensity * vd);
		color = mix(color, fogColor, clamp(fogF, 0.0, 1.0));
	}

	// ---- 地面反射：紫色地胶采样镜像场景 ----
	// 越斜着看（视线与地面夹角越小）倒影越强，正上方往下看倒影弱——就是菲涅耳近似
	if (reflective == 1) {
		vec2 uv = gl_FragCoord.xy / screenSize;
		// 一点水波似的扰动，让倒影不像是贴上去的镜面，更像打了蜡的 PVC 地胶
		vec2 wob = vec2(sin(worldPos.x * 2.1 + worldPos.z * 1.7),
			cos(worldPos.z * 2.7 - worldPos.x * 1.3)) * 0.0016;
		vec3 refl = texture(reflectionTex, uv + wob).rgb * 0.4;
		refl += texture(reflectionTex, uv + wob + vec2(0.0016, 0.0)).rgb * 0.15;
		refl += texture(reflectionTex, uv + wob - vec2(0.0016, 0.0)).rgb * 0.15;
		refl += texture(reflectionTex, uv + wob + vec2(0.0, 0.0016)).rgb * 0.15;
		refl += texture(reflectionTex, uv + wob - vec2(0.0, 0.0016)).rgb * 0.15;

		float fres = 0.22 + 0.52 * pow(1.0 - clamp(ndv, 0.0, 1.0), 3.0);
		color = mix(color, refl, clamp(fres, 0.0, 0.80));
	}

	fColor = vec4(color, alpha * texA);
}