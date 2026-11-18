#include "milkdrop/pixel_shader_noise_math.h"
#include "milkdrop/pixel_shader_translator.h"
#include <cassert>
#include <cmath>
#include <string>

int main() {
    using namespace milkdrop_shader;
    using namespace milkdrop_shader::noise;
    assert(cubic(10,20,40,50,0)==20 && cubic(10,20,40,50,1)==40);
    assert(cubic(0,64,128,192,0.5f)==96);
    assert(cubic(255,0,0,255,0.5f)==0);
    assert(cubic(0,255,255,0,0.5f)==255);
    const auto channel=[](const DdsMip& m,unsigned x,unsigned y,unsigned z,unsigned c) {
        return m.rgba[((size_t(z)*m.height+y)*m.width+x)*4+c];
    };
    for(const auto& s:specs) {
        const auto& texture=image(s);
        const auto& m=texture.mips.front();
        assert(m.width==s.size && m.height==s.size && m.depth==s.depth);
        assert(texture.volume==s.volume());
        assert(m.rgba.size()==size_t(s.size)*s.size*s.depth*4);
        assert(generate(s).mips.front().rgba==m.rgba);
        assert(texture.mips.size()==(s.volume()?1u:(s.size==256?9u:6u)));
        const auto n=s.size,k=s.spacing;
        // Verify the wrap seam and intermediate texels against cubic values
        // from four control points, not just a similarity measurement.
        if(k>1) for(unsigned c=0;c<4;++c) {
            const auto a=channel(m,n-2*k,0,0,c),b=channel(m,n-k,0,0,c);
            const auto d=channel(m,k,0,0,c),e=channel(m,0,0,0,c);
            assert(channel(m,n-k/2,0,0,c)==cubic(a,b,e,d,.5f));
            assert(channel(m,0,n-k/2,0,c)==cubic(channel(m,0,n-2*k,0,c),channel(m,0,n-k,0,c),e,channel(m,0,k,0,c),.5f));
            if(s.volume()) assert(channel(m,0,0,n-k/2,c)==cubic(channel(m,0,0,n-2*k,c),channel(m,0,0,n-k,c),e,channel(m,0,0,k,c),.5f));
        }
        if(!s.volume()) {
            const auto& next=texture.mips[1];
            assert(next.width==n/2);
            for(unsigned c=0;c<4;++c) assert(channel(next,0,0,0,c)==
                (channel(m,0,0,0,c)+channel(m,1,0,0,c)+channel(m,0,1,0,c)+channel(m,1,1,0,c)+2)/4);
        }
        const auto sampler=std::string("sampler_")+std::string(s.name);
        const auto text="shader_body { ret="+std::string(s.volume()?"tex3D(":"tex2D(")+sampler+(s.volume()?",float3(uv,0.5))":",uv)")+".xyz; }";
        for(auto stage:{Stage::Warp,Stage::Composite}) {
            const auto t=translate(stage,text);
            assert(t.supported && t.textures.size()==1 && t.textures[0].volume==s.volume());
            assert(t.glsl.find(s.volume()?"uniform sampler3D md_external_image_0":"uniform sampler2D md_external_image_0")!=std::string::npos);
            assert(t.glsl.find("md_noiseVolumeSample")==std::string::npos);
            assert(t.glsl.find("md_noiseSample")==std::string::npos);
        }
    }
    assert(spec("noise_mq")->size==256 && spec("noise_mq")->spacing==4);
    assert(spec("noise_hq")->size==256 && spec("noise_hq")->spacing==8);
    assert(spec("noisevol_hq")->size==32 && spec("noisevol_hq")->spacing==4);
    const auto alias=translate(Stage::Composite,"sampler sampler_pc_noise_hq; sampler sampler_fw_noise_hq; shader_body { ret=(tex2D(sampler_pc_noise_hq,uv)+tex2D(sampler_fw_noise_hq,uv)).xyz*texsize_noise_hq.z; }");
    assert(alias.supported && alias.textures.size()==2);
    assert(alias.textures[0].point && alias.textures[0].clamp && !alias.textures[1].point && !alias.textures[1].clamp);
    assert(alias.glsl.find("#define texsize_noise_hq vec4(")!=std::string::npos);
    const auto sizeOnly=translate(Stage::Composite,"shader_body { ret=texsize_noisevol_hq.xyz; }");
    assert(sizeOnly.supported && sizeOnly.textures.size()==1 && sizeOnly.textures[0].volume);
    assert(!translate(Stage::Composite,"shader_body { ret=tex2D(sampler_fc_noisevol_hq,uv).xyz; }").supported);
    assert(!translate(Stage::Composite,"shader_body { ret=tex3D(sampler_noise_hq,float3(uv,0.5)).xyz; }").supported);
    assert(!translate(Stage::Composite,"shader_body { ret=tex3D(sampler_main,float3(uv,0.5)).xyz; }").supported);
    assert(!translate(Stage::Composite,"shader_body { ret=tex3D(sampler_noisevol_mq,float3(uv,0.5)).xyz; }").supported);
    assert(!translate(Stage::Composite,"shader_body { ret=tex2D(sampler_noise_not_a_name,uv).xyz; }").supported);
    assert(translate(Stage::Composite,"sampler sampler_noise_hq; shader_body { ret=0; }").textures.empty());
}
