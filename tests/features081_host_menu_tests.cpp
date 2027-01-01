// Production host menu with a stateful GL boundary. This is not GPU rendering.
#include <GLES2/gl2.h>
#include <array>
#include <cassert>
#include <cmath>
#include <cstring>
#include <iostream>
#include <map>
struct Attr {GLint enabled=0,size=4,type=GL_FLOAT,normalized=0,stride=0,buffer=0;void*pointer=nullptr;};
struct GLState {GLint program=77,array=5,element=6;std::array<GLint,4>viewport{3,4,640,360};std::array<GLboolean,4>mask{1,0,1,0};std::array<Attr,16>attrs{};std::map<GLenum,bool>caps;};
GLState state;unsigned programs=0,deletedPrograms=0,shaders=0,deletedShaders=0,draws=0;
extern "C" {
GLuint glCreateShader(GLenum){return 100+(++shaders);}void glShaderSource(GLuint,GLsizei,const GLchar*const*,const GLint*){}void glCompileShader(GLuint){}void glGetShaderiv(GLuint,GLenum,GLint*v){*v=1;}void glDeleteShader(GLuint){++deletedShaders;}
GLuint glCreateProgram(){++programs;return 99;}void glAttachShader(GLuint,GLuint){}void glBindAttribLocation(GLuint,GLuint,const GLchar*){}void glLinkProgram(GLuint){}void glGetProgramiv(GLuint,GLenum,GLint*v){*v=1;}void glDeleteProgram(GLuint){++deletedPrograms;}
void glGetIntegerv(GLenum name,GLint*out){switch(name){case GL_CURRENT_PROGRAM:*out=state.program;break;case GL_ARRAY_BUFFER_BINDING:*out=state.array;break;case GL_ELEMENT_ARRAY_BUFFER_BINDING:*out=state.element;break;case GL_VIEWPORT:std::memcpy(out,state.viewport.data(),16);break;case GL_MAX_VERTEX_ATTRIBS:*out=16;break;default:assert(false);}}
void glGetBooleanv(GLenum name,GLboolean*out){assert(name==GL_COLOR_WRITEMASK);std::memcpy(out,state.mask.data(),4);}
GLboolean glIsEnabled(GLenum cap){return state.caps[cap];}void glEnable(GLenum cap){state.caps[cap]=true;}void glDisable(GLenum cap){state.caps[cap]=false;}
void glGetVertexAttribiv(GLuint id,GLenum name,GLint*out){auto&a=state.attrs.at(id);switch(name){case GL_VERTEX_ATTRIB_ARRAY_ENABLED:*out=a.enabled;break;case GL_VERTEX_ATTRIB_ARRAY_SIZE:*out=a.size;break;case GL_VERTEX_ATTRIB_ARRAY_TYPE:*out=a.type;break;case GL_VERTEX_ATTRIB_ARRAY_NORMALIZED:*out=a.normalized;break;case GL_VERTEX_ATTRIB_ARRAY_STRIDE:*out=a.stride;break;case GL_VERTEX_ATTRIB_ARRAY_BUFFER_BINDING:*out=a.buffer;break;default:assert(false);}}
void glGetVertexAttribPointerv(GLuint id,GLenum,void**out){*out=state.attrs.at(id).pointer;}
void glBindBuffer(GLenum target,GLuint value){if(target==GL_ARRAY_BUFFER)state.array=value;else{assert(target==GL_ELEMENT_ARRAY_BUFFER);state.element=value;}}
void glVertexAttribPointer(GLuint id,GLint size,GLenum type,GLboolean normalized,GLsizei stride,const void*pointer){auto&a=state.attrs.at(id);a.size=size;a.type=type;a.normalized=normalized;a.stride=stride;a.pointer=const_cast<void*>(pointer);a.buffer=state.array;}
void glEnableVertexAttribArray(GLuint id){state.attrs.at(id).enabled=1;}void glDisableVertexAttribArray(GLuint id){state.attrs.at(id).enabled=0;}
void glViewport(GLint x,GLint y,GLsizei w,GLsizei h){state.viewport={x,y,w,h};}void glUseProgram(GLuint p){state.program=p;}void glColorMask(GLboolean r,GLboolean g,GLboolean b,GLboolean a){state.mask={r,g,b,a};}
void glDrawArrays(GLenum mode,GLint first,GLsizei count){assert(mode==GL_TRIANGLES&&first==0&&count>0&&count%6==0&&state.array==0&&state.element==0&&state.program==99);
    assert((state.viewport==std::array<GLint,4>{0,0,1280,720}));for(auto&[cap,on]:state.caps)assert(!on);
    for(unsigned i=2;i<16;++i)assert(!state.attrs[i].enabled);
    auto&a=state.attrs[0];assert(a.enabled&&a.size==2&&a.stride==20&&state.attrs[1].enabled);
    for(int i=0;i<count;++i){const auto*v=(const float*)((const char*)a.pointer+i*a.stride);assert(std::isfinite(v[0])&&std::isfinite(v[1])&&std::fabs(v[0])<=1.001&&std::fabs(v[1])<=1.001);}
    ++draws;
}
}
#include "../source/runtime/platform/host_menu.cpp"
int main(){
    for(auto&glyph:tj::platform::glyphs)assert(std::strlen(glyph.rows)==35);
    for(unsigned ch=33;ch<=126;++ch){char display=(char)std::toupper(ch);bool found=false;for(auto&g:tj::platform::glyphs)found|=g.c==display;assert(found);}
    for(auto cap:{GL_DEPTH_TEST,GL_BLEND,GL_CULL_FACE,GL_SCISSOR_TEST,GL_STENCIL_TEST})state.caps[cap]=(cap%2)==0;
    for(unsigned i=0;i<16;++i){auto&a=state.attrs[i];a.enabled=i%3!=0;a.size=2+i%3;a.stride=24+i*4;a.buffer=20+i;a.pointer=(void*)(uintptr_t)(128+i*16);}
    auto before=state;
    for(unsigned n=0;n<500;++n){assert(tj::platform::DrawHostMenu("WOTW-NX - SAVE PROFILES",{"1 - ORIGINAL PROGRESS","2 - ABCDEFGHIJKLMNOPQRSTUVWX","3 - PLAYER THREE","4 - CREATE PROFILE","CONTROLLERS - CHANGE GRIP ORDER","RETURN TO TITLE"},n%6,"A SELECT  B BACK  Y RENAME"));
        assert(state.program==before.program&&state.array==before.array&&state.element==before.element&&state.viewport==before.viewport&&state.mask==before.mask&&state.caps==before.caps);
        for(unsigned i=0;i<16;++i){auto&a=state.attrs[i];auto&b=before.attrs[i];assert(a.enabled==b.enabled&&a.size==b.size&&a.type==b.type&&a.normalized==b.normalized&&a.stride==b.stride&&a.buffer==b.buffer&&a.pointer==b.pointer);}}
    tj::platform::DestroyHostMenu();assert(programs==1&&deletedPrograms==1&&shaders==2&&deletedShaders==2&&draws==500);
    std::cout<<"{\"passed\":true,\"production_menu_draws\":500,\"gl_state_restored\":true,\"printable_name_glyphs_complete\":true,\"gpu_or_switch_tested\":false}\n";
}
