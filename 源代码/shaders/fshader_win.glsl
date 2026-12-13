#version 330 core

// ---------------------------------------------------------------------------
// 片元着色器：Phong 光照（点光源 + 环境光）+ 可选纹理 + 阴影 pass
// 颜色 = 基色 * (环境光 + 漫反射) + 高光
// 基色：useTexture == 1 时取纹理，否则取材质颜色
// ---------------------------------------------------------------------------
in vec3 worldPos;
in vec3 normalDir;
in vec2 texCoord;

uniform vec3 eye_position;		// 相机位置
uniform vec3 lightPos;			// 点光源位置
uniform vec3 lightColor;		// 点光源颜色
uniform vec3 ambientColor;		// 环境光颜色
uniform float lightConstant;	// 衰减常数项
uniform float lightLinear;		// 衰减一次项
uniform float lightQuadratic;	// 衰减二次项

uniform vec3 baseColor;			// 物体基色
uniform float specularStrength;	// 高光强度
uniform float shininess;		// 高光指数
uniform int useTexture;			// 1 = 使用纹理
uniform int useTexAlpha;		// 1 = 用纹理自带的 alpha（画「不透明的彩色字」时必须开）
uniform int unlit;				// 1 = 不参与光照（灯泡等自发光物体）
uniform int isShadow;			// 1 = 阴影 pass
uniform sampler2D texture0;		// 纹理
uniform float alpha;			// 整体不透明度（1 = 不透明，击球范围球体用 0.3 之类的半透明）

out vec4 fColor;

void main()
{
	// 阴影 pass：半透明黑色，叠加在地面上形成柔和阴影
	if (isShadow == 1) {
		fColor = vec4(0.0, 0.0, 0.0, 0.35);
		return;
	}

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

	// 自发光物体：不受光照影响
	if (unlit == 1) {
		fColor = vec4(albedo, alpha * texA);
		return;
	}

	vec3 N = normalize(normalDir);
	vec3 L = normalize(lightPos - worldPos);
	vec3 V = normalize(eye_position - worldPos);
	vec3 H = normalize(L + V);

	// 距离衰减
	float dist = length(lightPos - worldPos);
	float attenuation = 1.0 / (lightConstant
		+ lightLinear * dist
		+ lightQuadratic * dist * dist);

	// 双面光照：三角形绕序不一致时也能正常受光
	float ndl = max(dot(N, L), 0.0);
	if (dot(N, V) < 0.0) {
		ndl = max(dot(-N, L), 0.0);
	}

	vec3 ambient = ambientColor * albedo;
	vec3 diffuse = lightColor * albedo * ndl * attenuation;
	vec3 specular = lightColor * specularStrength
		* pow(max(dot(N, H), 0.0), shininess) * attenuation;

	fColor = vec4(ambient + diffuse + specular, alpha * texA);
}