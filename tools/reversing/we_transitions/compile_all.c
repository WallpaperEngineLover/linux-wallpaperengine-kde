// Compiles and links the vertex and pixel shader of all 27 WE transitions in a surfaceless Mesa EGL context (glslang accepts things Mesa
// refuses, so this is the check that counts):
//   gcc -o compile_all compile_all.c -lEGL -lGL && ./compile_all <vertex shader text> <pixel shader text>
// the texts are the two raw strings of src/WallpaperEngine/Render/WeTransitionShaders.cpp
#include <EGL/egl.h>
#include <EGL/eglext.h>
#include <GL/gl.h>
#include <GL/glext.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static char* slurp(const char* p){FILE*f=fopen(p,"rb");fseek(f,0,SEEK_END);long n=ftell(f);fseek(f,0,SEEK_SET);char*b=malloc(n+1);fread(b,1,n,f);b[n]=0;fclose(f);return b;}
#define P(T,N) static T N;
P(PFNGLCREATESHADERPROC,glCreateShader_) P(PFNGLSHADERSOURCEPROC,glShaderSource_) P(PFNGLCOMPILESHADERPROC,glCompileShader_)
P(PFNGLGETSHADERIVPROC,glGetShaderiv_) P(PFNGLGETSHADERINFOLOGPROC,glGetShaderInfoLog_) P(PFNGLCREATEPROGRAMPROC,glCreateProgram_)
P(PFNGLATTACHSHADERPROC,glAttachShader_) P(PFNGLLINKPROGRAMPROC,glLinkProgram_) P(PFNGLGETPROGRAMIVPROC,glGetProgramiv_) P(PFNGLGETPROGRAMINFOLOGPROC,glGetProgramInfoLog_)

int main(int argc,char**argv){
  PFNEGLGETPLATFORMDISPLAYEXTPROC gpd=(void*)eglGetProcAddress("eglGetPlatformDisplayEXT"); EGLDisplay d=gpd(EGL_PLATFORM_SURFACELESS_MESA,EGL_DEFAULT_DISPLAY,NULL);
  eglInitialize(d,0,0); eglBindAPI(EGL_OPENGL_API);
  EGLint ca[]={EGL_RENDERABLE_TYPE,EGL_OPENGL_BIT,EGL_NONE}; EGLConfig c; EGLint n;
  eglChooseConfig(d,ca,&c,1,&n);
  EGLint cx[]={EGL_CONTEXT_MAJOR_VERSION,3,EGL_CONTEXT_MINOR_VERSION,3,EGL_CONTEXT_OPENGL_PROFILE_MASK,EGL_CONTEXT_OPENGL_CORE_PROFILE_BIT,EGL_NONE};
  EGLContext x=eglCreateContext(d,c,EGL_NO_CONTEXT,cx);
  if(!eglMakeCurrent(d,EGL_NO_SURFACE,EGL_NO_SURFACE,x)){printf("no context\n");return 2;}
  glCreateShader_=(void*)eglGetProcAddress("glCreateShader");glShaderSource_=(void*)eglGetProcAddress("glShaderSource");glCompileShader_=(void*)eglGetProcAddress("glCompileShader");
  glGetShaderiv_=(void*)eglGetProcAddress("glGetShaderiv");glGetShaderInfoLog_=(void*)eglGetProcAddress("glGetShaderInfoLog");glCreateProgram_=(void*)eglGetProcAddress("glCreateProgram");
  glAttachShader_=(void*)eglGetProcAddress("glAttachShader");glLinkProgram_=(void*)eglGetProcAddress("glLinkProgram");glGetProgramiv_=(void*)eglGetProcAddress("glGetProgramiv");glGetProgramInfoLog_=(void*)eglGetProcAddress("glGetProgramInfoLog");
  printf("%s\n",glGetString(GL_RENDERER));
  char*vs=slurp(argv[1]),*fs=slurp(argv[2]); int bad=0;
  for(int i=0;i<27;i++){
    GLuint s[2];const char*src[2]={vs,fs};GLenum t[2]={GL_VERTEX_SHADER,GL_FRAGMENT_SHADER};
    for(int k=0;k<2;k++){
      char*txt=malloc(strlen(src[k])+64);const char*nl=strchr(src[k],'\n');int pre=nl-src[k]+1;
      memcpy(txt,src[k],pre);sprintf(txt+pre,"#define FADEEFFECT %d\n",i);strcpy(txt+strlen(txt),nl+1);
      s[k]=glCreateShader_(t[k]);glShaderSource_(s[k],1,(const char**)&txt,NULL);glCompileShader_(s[k]);
      GLint ok;glGetShaderiv_(s[k],GL_COMPILE_STATUS,&ok);
      if(!ok){char log[2048];glGetShaderInfoLog_(s[k],2047,NULL,log);printf("effect %d %s: %s\n",i,k?"frag":"vert",log);bad=1;}
    }
    GLuint p=glCreateProgram_();glAttachShader_(p,s[0]);glAttachShader_(p,s[1]);glLinkProgram_(p);
    GLint ok;glGetProgramiv_(p,GL_LINK_STATUS,&ok);if(!ok){char log[2048];glGetProgramInfoLog_(p,2047,NULL,log);printf("effect %d link: %s\n",i,log);bad=1;}
  }
  printf(bad?"FAIL\n":"all 27 compile and link\n");return bad;
}
