#include "milkdrop/external_texture.h"
#include "milkdrop/pixel_shader_translator.h"
#include <cassert>
#include <iostream>

int main() {
    using namespace milkdrop_shader;
    namespace fs = std::filesystem;
    auto a = externalTexture("sampler_pc_Billy");
    assert(a.name == "Billy" && a.point && a.clamp);
    auto b = externalTexture("sampler_fw_rand02_smalltiled");
    assert(!b.point && !b.clamp && textureSizeName(b) == "texsize_rand02");
    assert(randomTextureName("rand00") && randomTextureName("rand15_a"));
    assert(!randomTextureName("rand16") && !randomTextureName("rand99") && !randomTextureName("rand01a"));
    std::vector<fs::path> global{"/g/BILLY.PNG","/g/billy.DDS","/g/billy.jpg","/g/smallTiled1.JPG","/g/smalltiled2.png"};
    std::vector<fs::path> local{"/l/Billy.JPG","/l/billy.bmp"};
    const auto names = namedTextureCandidates("Billy", global, local);
    assert((names == std::vector<fs::path>{global[2],global[1],global[0],local[0],local[1]}));
    assert((randomTextureCandidates("rand02_smalltiled",global) == std::vector<fs::path>{global[3],global[4]}));
    auto translation = translate(Stage::Composite, R"(
        sampler sampler_unused;
        sampler sampler_pc_billy;
        sampler sampler_fw_rand02_smalltiled;
        float4 texsize_billy;
        float4 texsize_rand02;
        shader_body {
            if (texsize_billy.x > 0) { ret = tex2D(sampler_pc_billy,uv).rgb; }
            ret += tex2D(sampler_fw_rand02_smalltiled, uv*texsize_rand02.zw).rgb;
        }
    )");
    assert(translation.supported && translation.textures.size() == 2);
    assert(translation.textures[0].name == "billy" && translation.textures[1].name == "rand02_smalltiled");
    assert(translation.glsl.find("binding=6) uniform sampler2D md_external_image_0") != std::string::npos);
    assert(translation.glsl.find("binding=7) uniform sampler2D md_external_image_1") != std::string::npos);
    assert(translation.glsl.find("samplerId == sampler_pc_billy) return texture(md_external_image_0,coord)") != std::string::npos);
    assert(translation.glsl.find("#define texsize_rand02 vec4(vec2(textureSize(md_external_image_1,0))") != std::string::npos);
    assert(!translate(Stage::Composite,"shader_body { ret=tex2D(sampler_billy,uv).rgb; }").supported);
    const auto volume = translate(Stage::Composite,"sampler sampler_billy; float4 texsize_billy; shader_body { ret=tex3D(sampler_billy,float3(uv,0)).rgb*texsize_billy.z; }");
    assert(volume.supported && volume.textures.size()==1 && volume.textures[0].volume);
    assert(volume.glsl.find("uniform sampler3D md_external_image_0") != std::string::npos);
    assert(volume.glsl.find("textureSize(md_external_image_0,0).xy") != std::string::npos);
    assert(!translate(Stage::Composite,"sampler sampler_billy; shader_body { ret=tex3D(sampler_billy,float3(uv,0)).rgb+tex2D(sampler_billy,uv).rgb; }").supported);
    assert(!translate(Stage::Composite,"float4 texsize_billy; shader_body { ret=texsize_billy.xyz; }").supported);
    std::string many, body;
    for (int i=0; i<9; ++i) {
        const auto name = "sampler_file" + std::to_string(i);
        many += "sampler " + name + ";";
        body += "ret += tex2D(" + name + ",uv).rgb;";
    }
    assert(!translate(Stage::Composite,many+"shader_body {"+body+"}").supported);
    std::cout << "external textures: naming, lookup, random subsets, translation and limits passed\n";
}
