/* Every effect is a small fragment shader (a program run for each pixel by the graphics chip). GLES 2. */
#define HEAD "#ifdef GL_ES\n#ifdef GL_FRAGMENT_PRECISION_HIGH\nprecision highp float;\n#else\nprecision mediump float;\n#endif\n#endif\nvarying vec2 v;\n"
/* CUR(p) = the game's picture at the place p of the screen. On a phone the picture is only part of the screen: map says where it is, and towards its edges it fades into our own drawing of what goes past them (wheel). */
#define GAME "uniform sampler2D cur;\n#ifdef PHONE\nuniform vec4 map; uniform vec2 asp, mid; uniform float fade, wheel_on; uniform sampler2D wheel;\n" \
"vec3 CUR(vec2 p){ vec2 g=p*map.xy+map.zw, i=step(vec2(0.0),g)*step(g,vec2(1.0)), e=smoothstep(vec2(0.0),vec2(0.05),g)*smoothstep(vec2(0.0),vec2(0.05),1.0-g); vec3 c=texture2D(cur,g).rgb*i.x*i.y; float k=mix(1.0,e.x*e.y,fade); if(wheel_on>0.5){ vec3 w=texture2D(wheel,p).rgb; return mix(w,mix(w,c,smoothstep(0.01,0.07,max(c.r,max(c.g,c.b)))),k); } return c*k; }\n" \
"#define CORNER false\n#else\n#define asp vec2(1.333,1.0)\n#define mid vec2(0.5)\n#define CUR(p) texture2D(cur,p).rgb\n#define CORNER (v.x<0.45&&v.y<0.22)\n#endif\n"
static const char *VS = "attribute vec2 p; varying vec2 v; uniform vec2 flip; void main(){ v=p; if(flip.x>0.5) v.y=1.0-v.y; gl_Position=vec4(p*2.0-1.0,0.0,1.0); }";

/* 1. Trails: last frame's trails, zoomed outward a touch, tinted round the colour wheel and faded, plus this frame's bright parts.
      The score corner is left out so it stays readable. */
static const char *FS_TRAIL = HEAD GAME
"uniform sampler2D prev; uniform vec4 z; uniform mat3 hue; uniform float keep, soft;"   /* z: scale, sin, centre */
"void main(){ vec2 d=v-z.zw; d=vec2(d.x-d.y*z.y*asp.y/asp.x, d.y+d.x*z.y*asp.x/asp.y)*z.x; \n"
"#ifdef SOFT\n vec2 b=soft*vec2(0.0046)/asp, e=d+z.zw; vec3 pv=(texture2D(prev,e+b).rgb+texture2D(prev,e-b).rgb+texture2D(prev,e+vec2(b.x,-b.y)).rgb+texture2D(prev,e+vec2(-b.x,b.y)).rgb)*0.25;\n#else\n vec3 pv=texture2D(prev,d+z.zw).rgb;\n#endif\n"
" vec3 o=hue*pv*keep-0.006;"
" vec3 c=CUR(v); float m=max(c.r,max(c.g,c.b)); c*=smoothstep(0.35-0.3*soft,0.75-0.3*soft,m); if(CORNER) c=vec3(0.0);"
" gl_FragColor=vec4(max(max(o,0.0),c),1.0); }";

/* 2. Glow: keep the bright parts at quarter size, then blur across and down. */
static const char *FS_BRIGHT = HEAD GAME
"uniform vec2 px;"
"void main(){ vec3 c=(CUR(v+px*vec2(-1.,-1.))+CUR(v+px*vec2(1.,-1.))+CUR(v+px*vec2(-1.,1.))+CUR(v+px))*0.25;"
" float m=max(c.r,max(c.g,c.b)); gl_FragColor=vec4(c*smoothstep(0.12,0.6,m),1.0); }";
static const char *FS_BLUR = HEAD
"uniform sampler2D cur; uniform vec2 px;"
"void main(){ vec3 c=texture2D(cur,v).rgb*0.227+(texture2D(cur,v+px*1.385).rgb+texture2D(cur,v-px*1.385).rgb)*0.316+(texture2D(cur,v+px*3.231).rgb+texture2D(cur,v-px*3.231).rgb)*0.0703;"
" gl_FragColor=vec4(c,1.0); }";

/* 3. Backdrop: slow colour, drawn tiny and stretched, that swells with the beat. Five kinds; each level has its own kind and colours. */
static const char *FS_BACK = HEAD GAME
"uniform float t, beat, h, kind;"
"void main(){ vec2 q=(v-mid)*asp*3.0; float r=length(q), a=atan(q.y,q.x), s;"
" if(kind<0.5) s=sin(r*3.0-t*1.3+sin(a*3.0+t*0.4)*1.2)+sin(q.x*1.7+t*0.6)+sin(q.y*2.1-t*0.5+q.x);"                 /* swirl */
" else if(kind<1.5) s=2.4*sin(3.5/(r+0.25)+t*2.0)*(0.6+0.4*sin(a*8.0+t*0.7))+0.5;"                                   /* tunnel */
" else if(kind<2.5) { float k=abs(sin(a*5.0+t*0.35+sin(r*2.0-t)*0.6)); s=3.0*k*k*k; }"                                /* sunburst */
" else if(kind<3.5) s=2.6*sin(q.x*4.0+sin(t*0.7+q.y*2.0))*sin(q.y*4.0+cos(t*0.6+q.x*2.0))+0.5;"                      /* cells */
" else s=2.6*sin(a*3.0+r*5.0-t*1.6)+0.3;"                                                                              /* spiral */
" float b=smoothstep(0.2,2.6,s)*(0.35+beat); vec3 c=0.5+0.5*cos(6.283*(h+s*0.10+vec3(0.0,0.33,0.67)));"
" gl_FragColor=vec4(c*b*smoothstep(0.05,0.9,r),1.0); }";

/* 4. Put it together. WAVE, SOFT and SCAN are only compiled in when used, so they cost nothing the rest of the time. */
static const char *FS_MIX = HEAD GAME
"uniform sampler2D trail, glow, wide, back; uniform vec4 amt; uniform vec4 fx; uniform vec4 wave; uniform vec2 res; uniform float soft, slow;"  /* amt: trails glow wide back */
"void main(){ vec2 u=v;\n"
"#ifdef WAVE\n vec2 d=(v-wave.xy)*asp; float r=length(d); float k=(r-wave.z)*9.0; k=exp(-k*k)*wave.w; u-=d/max(r,0.01)*k*0.045;\n#endif\n"
" vec2 s=u*res, f=fract(s)-0.5; vec2 sh=(floor(s)+0.5+clamp(f*2.0,-0.5,0.5)*step(0.25,abs(f)))/res;\n"
" vec3 c=CUR(mix(sh,u,fx.w));\n"
"#ifdef SOFT\n if(!CORNER) { vec3 bl=(CUR(u+vec2(0.004,0.0))+CUR(u-vec2(0.004,0.0))+CUR(u+vec2(0.0,0.0053))+CUR(u-vec2(0.0,0.0053)))*0.25; c=mix(c,max(bl,texture2D(trail,u).rgb*0.95)+texture2D(glow,u).rgb*0.3,soft); }\n#endif\n"
" float m=max(c.r,max(c.g,c.b));"
" vec3 o=c+texture2D(back,u).rgb*amt.w*(1.0-smoothstep(0.03,0.22,m));"
" vec3 tr=texture2D(trail,u).rgb*amt.x; o=max(o,tr*(1.0-0.5*m)); vec3 g=texture2D(glow,u).rgb*amt.y+texture2D(wide,u).rgb*amt.z; o=o+g*(1.0-o*0.6);\n"
"#ifdef WAVE\n o+=k*vec3(0.25,0.45,0.6);\n#endif\n"
" o=mix(o,dot(o,vec3(0.35,0.5,0.15))*vec3(0.55,0.95,1.35),slow*0.65); o=o*(1.0+fx.y)+vec3(fx.x,0.0,fx.x*0.25);\n"
"#ifdef SCAN\n o*=1.0-fx.z*step(0.5,fract(v.y*240.0));\n#endif\n"
" gl_FragColor=vec4(o,1.0); }";

/* The pattern behind the game's menus, on a phone: coloured panels, added together. fit turns places in the game's picture into places on the screen. */
static const char *VS_WHEEL = "attribute vec2 p; attribute vec3 c; varying vec3 k; uniform vec4 fit; void main(){ k=c; gl_Position=vec4(p*fit.xy+fit.zw,0.0,1.0); }";
static const char *FS_WHEEL = "#ifdef GL_ES\nprecision mediump float;\n#endif\nvarying vec3 k; void main(){ gl_FragColor=vec4(k,1.0); }";
static const char *VS_PIC = "attribute vec4 p; attribute vec3 c; attribute vec2 m; varying vec2 v; varying vec3 k; varying vec2 b; uniform vec4 fit; void main(){ v=p.zw; k=c; b=m; gl_Position=vec4(p.xy*fit.xy+fit.zw,0.0,1.0); }";
static const char *FS_PIC = HEAD "uniform sampler2D cur; uniform float bright; varying vec3 k; varying vec2 b; void main(){ vec4 t=texture2D(cur,v); if(t.a<0.2) discard; float s=step(t.a,0.75); gl_FragColor=vec4(min(t.rgb*k,1.0)*mix(1.0,b.x,s)*bright,mix(1.0,b.y,s)*bright); }";
static const char *FS_COPY = HEAD "uniform sampler2D cur; uniform vec4 col; void main(){ gl_FragColor=vec4(max(texture2D(cur,v).rgb*col.rgb-0.004,0.0),1.0); }";
static const char *VS_TXT = "attribute vec4 p; varying vec2 v; void main(){ v=p.zw; gl_Position=vec4(p.x*2.0-1.0,1.0-p.y*2.0,0.0,1.0); }";
static const char *FS_TXT = HEAD "uniform sampler2D cur; uniform vec4 col; void main(){ float a=v.x<0.0?1.0:texture2D(cur,v).r; gl_FragColor=vec4(col.rgb,col.a*a); }";
