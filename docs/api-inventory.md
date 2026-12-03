# Inventário da API importada pelo The Sims 3.s3e

Gerado por `tools/gen_api.py` a partir da tabela de símbolos do XE3U (bloco tipo 0) — 334 imports. Prioridade: **boot** (necessário para chegar ao menu), **game** (gameplay), **ignore** (stub que retorna erro/0 é suficiente).

Tipos de argumento (ABI guest AAPCS soft-float, um slot de 32 bits cada; args 5+ na pilha): `i` int32, `u` uint32, `p` ponteiro guest, `s` string guest, `f` float (bits), `x` GLfixed, `l` 64 bits (par de registradores alinhado). Retorno `l` = r0:r1.

## Resumo

| módulo | imports | boot | game | ignore |
|---|---|---|---|---|
| Accelerometer | 6 | 0 | 0 | 6 |
| Audio | 7 | 0 | 7 | 0 |
| Compression | 4 | 4 | 0 | 0 |
| Config | 2 | 2 | 0 | 0 |
| Debug | 7 | 6 | 0 | 1 |
| Device | 11 | 7 | 4 | 0 |
| EGL | 19 | 19 | 0 | 0 |
| Ext | 1 | 1 | 0 | 0 |
| File | 14 | 11 | 3 | 0 |
| GL | 4 | 4 | 0 | 0 |
| GL ES1 | 64 | 0 | 64 | 0 |
| GL ES2/3 | 163 | 0 | 163 | 0 |
| Keyboard | 3 | 0 | 3 | 0 |
| Memory | 7 | 7 | 0 | 0 |
| Pointer | 5 | 1 | 4 | 0 |
| Socket | 1 | 0 | 0 | 1 |
| Sound | 6 | 0 | 6 | 0 |
| Surface | 6 | 5 | 1 | 0 |
| Timer | 4 | 2 | 2 | 0 |

## Calling convention

- Guest: ARM (ARMv5TE+, interworking com Thumb), **soft-float** — ver docs/s3e-format.md §6.
- Retorno de 64 bits (`s3eTimerGetMs`, `s3eTimerGetUTC`, `s3eFileGetFileInt`) em r0 (low) : r1 (high).
- Floats GL (`glClearColor`, `glUniform*f`...) chegam como bits inteiros em r0–r3/pilha.
- Callbacks registrados pelo jogo (`s3eDeviceRegister`, `s3ePointerRegister`, `s3eTimerSetTimer`, user filesystem do derbh, `s3eMemorySetUserMemMgr`) são ponteiros guest: o host precisa chamá-los executando a CPU emulada (`(systemData, userData)` → int32).

## Accelerometer

| # | função | ret | args | prioridade | notas |
|---|---|---|---|---|---|
| 118 | `s3eAccelerometerStop` | i | `` | ignore |  |
| 157 | `s3eAccelerometerGetZ` | i | `` | ignore |  |
| 228 | `s3eAccelerometerGetY` | i | `` | ignore |  |
| 251 | `s3eAccelerometerStart` | i | `` | ignore | retornar erro/sem sensor |
| 263 | `s3eAccelerometerGetInt` | i | `u` | ignore |  |
| 308 | `s3eAccelerometerGetX` | i | `` | ignore |  |

## Audio

| # | função | ret | args | prioridade | notas |
|---|---|---|---|---|---|
| 24 | `s3eAudioPlay` | i | `su` | game | MP3 do OBB (audio/*.mp3) |
| 81 | `s3eAudioSetInt` | i | `ui` | game |  |
| 109 | `s3eAudioStop` | v | `` | game |  |
| 146 | `s3eAudioPause` | i | `` | game |  |
| 152 | `s3eAudioGetInt` | i | `u` | game |  |
| 182 | `s3eAudioIsCodecSupported` | i | `u` | game |  |
| 326 | `s3eAudioResume` | i | `` | game |  |

## Compression

| # | função | ret | args | prioridade | notas |
|---|---|---|---|---|---|
| 72 | `s3eCompressionDecompRead` | i | `ppupp` | boot |  |
| 214 | `s3eCompressionDecomp` | i | `pupp` | boot | (src,len,&dst,&dstlen,type) — 5º arg na pilha |
| 319 | `s3eCompressionDecompInit` | p | `u` | boot | contexto de streaming (LZMA/zlib) |
| 329 | `s3eCompressionDecompFinal` | i | `p` | boot |  |

## Config

| # | função | ret | args | prioridade | notas |
|---|---|---|---|---|---|
| 111 | `s3eConfigGetInt` | i | `ssp` | boot | lê app.icf |
| 309 | `s3eConfigGetString` | i | `ssp` | boot | out buffer S3E_CONFIG_STRING_MAX=128 |

## Debug

| # | função | ret | args | prioridade | notas |
|---|---|---|---|---|---|
| 143 | `s3eDebugGetInt` | i | `u` | boot |  |
| 164 | `s3eDebugIsDebuggerPresent` | i | `` | boot | retorna 0 |
| 175 | `s3eDebugTraceLine` | v | `s` | boot | log |
| 185 | `s3eDebugErrorShow` | i | `us` | boot | log + continuar |
| 212 | `s3eDebugAssertShow` | i | `us` | boot | log + ignorar |
| 276 | `s3eDebugPrint` | v | `iisi` | ignore | (x,y,str,wrap) |
| 315 | `s3eDebugOutputString` | v | `s` | boot | log |

## Device

| # | função | ret | args | prioridade | notas |
|---|---|---|---|---|---|
| 52 | `s3eDeviceCheckQuitRequest` | i | `` | boot |  |
| 54 | `s3eDeviceYieldUntilEvent` | v | `i` | boot |  |
| 82 | `s3eDeviceRequestQuit` | v | `` | game |  |
| 132 | `s3eDeviceUnRegister` | i | `up` | boot |  |
| 159 | `s3eDeviceSetInt` | i | `ui` | game | backlight etc. |
| 167 | `s3eDeviceGetInt` | i | `u` | boot | OS, arch, mem, idioma... |
| 169 | `s3eDeviceAbort` | v | `` | game |  |
| 170 | `s3eDeviceExit` | v | `i` | game | encerra o processo |
| 258 | `s3eDeviceYield` | v | `i` | boot | bombeia eventos SDL |
| 266 | `s3eDeviceRegister` | i | `upp` | boot | callbacks pause/unpause/exit (chamados no guest) |
| 280 | `s3eDeviceGetString` | s | `u` | boot | ponteiro para string em memória guest |

## EGL

| # | função | ret | args | prioridade | notas |
|---|---|---|---|---|---|
| 55 | `eglGetConfigs` | i | `ppip` | boot | `EGLBoolean eglGetConfigs(EGLDisplay dpy, EGLConfig *configs, EGLint config_size, EGLint *num_config)` |
| 57 | `eglGetProcAddress` | i | `p` | boot | `__eglMustCastToProperFunctionPointerType eglGetProcAddress(const char *procname)` |
| 61 | `eglQueryContext` | i | `ppip` | boot | `EGLBoolean eglQueryContext(EGLDisplay dpy, EGLContext ctx, EGLint attribute, EGLint *value)` |
| 79 | `eglInitialize` | i | `ppp` | boot | `EGLBoolean eglInitialize(EGLDisplay dpy, EGLint *major, EGLint *minor)` |
| 85 | `eglGetCurrentContext` | p | `` | boot | `EGLContext eglGetCurrentContext(void)` |
| 99 | `eglDestroyContext` | i | `pp` | boot | `EGLBoolean eglDestroyContext(EGLDisplay dpy, EGLContext ctx)` |
| 110 | `eglCreateContext` | p | `pppp` | boot | `EGLContext eglCreateContext(EGLDisplay dpy, EGLConfig config, EGLContext share_context, const EGLint *attrib_list)` |
| 114 | `eglMakeCurrent` | i | `pppp` | boot | `EGLBoolean eglMakeCurrent(EGLDisplay dpy, EGLSurface draw, EGLSurface read, EGLContext ctx)` |
| 119 | `eglGetCurrentDisplay` | p | `` | boot | `EGLDisplay eglGetCurrentDisplay(void)` |
| 122 | `eglQueryString` | p | `pi` | boot | `const char * eglQueryString(EGLDisplay dpy, EGLint name)` |
| 133 | `eglGetCurrentSurface` | p | `i` | boot | `EGLSurface eglGetCurrentSurface(EGLint readdraw)` |
| 145 | `eglSwapBuffers` | i | `pp` | boot | `EGLBoolean eglSwapBuffers(EGLDisplay dpy, EGLSurface surface)` |
| 158 | `eglGetConfigAttrib` | i | `ppip` | boot | `EGLBoolean eglGetConfigAttrib(EGLDisplay dpy, EGLConfig config, EGLint attribute, EGLint *value)` |
| 176 | `eglDestroySurface` | i | `pp` | boot | `EGLBoolean eglDestroySurface(EGLDisplay dpy, EGLSurface surface)` |
| 226 | `eglGetError` | i | `` | boot | `EGLint eglGetError(void)` |
| 284 | `eglBindAPI` | i | `u` | boot | `EGLBoolean eglBindAPI(EGLenum api)` |
| 296 | `eglGetDisplay` | p | `p` | boot | `EGLDisplay eglGetDisplay(EGLNativeDisplayType display_id)` |
| 301 | `eglTerminate` | i | `p` | boot | `EGLBoolean eglTerminate(EGLDisplay dpy)` |
| 321 | `eglCreateWindowSurface` | p | `pppp` | boot | `EGLSurface eglCreateWindowSurface(EGLDisplay dpy, EGLConfig config, EGLNativeWindowType win, const EGLint *attrib_list)` |

## Ext

| # | função | ret | args | prioridade | notas |
|---|---|---|---|---|---|
| 234 | `s3eExtGetHash` | i | `upi` | boot | extensões EDK (licença EA, ads, billing): retornar falha |

## File

| # | função | ret | args | prioridade | notas |
|---|---|---|---|---|---|
| 18 | `s3eFileGetChar` | i | `p` | boot |  |
| 23 | `s3eFileAddUserFileSys` | i | `p` | boot | derbh registra o FS do res.dz (struct de callbacks) |
| 35 | `s3eFileOpenFromMemory` | p | `pu` | boot |  |
| 68 | `s3eFileClose` | i | `p` | boot |  |
| 75 | `s3eFileSeek` | i | `pii` | boot | S3E_FILESEEK_SET/CUR/END |
| 78 | `s3eFileGetFileInt` | l | `su` | game | S3E_FILE_ISFILE/ISDIR/SIZE/MODIFIED_DATE (int64) |
| 86 | `s3eFileRead` | u | `uuup` | boot | retorna nº de ITENS lidos |
| 106 | `s3eFileMakeDirectory` | i | `s` | game | pasta de saves |
| 130 | `s3eFileGetSize` | i | `p` | boot |  |
| 202 | `s3eFileOpen` | p | `ss` | boot | mapeia ram://, rom://, raiz; monta res.dz (derbh) |
| 225 | `s3eFileWrite` | u | `puup` | game | saves |
| 265 | `s3eFileCheckExists` | i | `s` | boot |  |
| 299 | `s3eFileGetError` | i | `` | boot |  |
| 323 | `s3eFileTell` | i | `p` | boot |  |

## GL

| # | função | ret | args | prioridade | notas |
|---|---|---|---|---|---|
| 27 | `s3eGLGetInt` | i | `u` | boot | S3E_GL_VERSION / MUST_SUSPEND... |
| 51 | `s3eGLRegister` | i | `upp` | boot | suspend/resume do contexto |
| 74 | `s3eGLUnRegister` | i | `up` | boot |  |
| 181 | `s3eGLGetNativeWindow` | p | `` | boot | handle opaco p/ eglCreateWindowSurface |

## GL ES1

| # | função | ret | args | prioridade | notas |
|---|---|---|---|---|---|
| 20 | `glColor4f` | v | `ffff` | game | `void glColor4f(GLfloat red, GLfloat green, GLfloat blue, GLfloat alpha)` |
| 28 | `glMaterialxv` | v | `uup` | game | `void glMaterialxv(GLenum face, GLenum pname, const GLfixed *param)` |
| 31 | `glOrthof` | v | `ffffff` | game | `void glOrthof(GLfloat l, GLfloat r, GLfloat b, GLfloat t, GLfloat n, GLfloat f)` |
| 34 | `glMaterialfv` | v | `uup` | game | `void glMaterialfv(GLenum face, GLenum pname, const GLfloat *params)` |
| 36 | `glClipPlanef` | v | `up` | game | `void glClipPlanef(GLenum p, const GLfloat *eqn)` |
| 37 | `glDepthRangex` | v | `xx` | game | `void glDepthRangex(GLfixed n, GLfixed f)` |
| 38 | `glTexParameterx` | v | `uux` | game | `void glTexParameterx(GLenum target, GLenum pname, GLfixed param)` |
| 41 | `glLightModelf` | v | `uf` | game | `void glLightModelf(GLenum pname, GLfloat param)` |
| 44 | `glClientActiveTexture` | v | `u` | game | `void glClientActiveTexture(GLenum texture)` |
| 45 | `glEnableClientState` | v | `u` | game | `void glEnableClientState(GLenum array)` |
| 48 | `glTranslatef` | v | `fff` | game | `void glTranslatef(GLfloat x, GLfloat y, GLfloat z)` |
| 49 | `glFogx` | v | `ux` | game | `void glFogx(GLenum pname, GLfixed param)` |
| 56 | `glMaterialf` | v | `uuf` | game | `void glMaterialf(GLenum face, GLenum pname, GLfloat param)` |
| 58 | `glFogfv` | v | `up` | game | `void glFogfv(GLenum pname, const GLfloat *params)` |
| 62 | `glTexEnvx` | v | `uux` | game | `void glTexEnvx(GLenum target, GLenum pname, GLfixed param)` |
| 64 | `glNormal3x` | v | `xxx` | game | `void glNormal3x(GLfixed nx, GLfixed ny, GLfixed nz)` |
| 84 | `glLightModelxv` | v | `up` | game | `void glLightModelxv(GLenum pname, const GLfixed *param)` |
| 87 | `glLightModelfv` | v | `up` | game | `void glLightModelfv(GLenum pname, const GLfloat *params)` |
| 88 | `glMultMatrixx` | v | `p` | game | `void glMultMatrixx(const GLfixed *m)` |
| 92 | `glLineWidthx` | v | `x` | game | `void glLineWidthx(GLfixed width)` |
| 103 | `glLoadIdentity` | v | `` | game | `void glLoadIdentity(void)` |
| 105 | `glLightfv` | v | `uup` | game | `void glLightfv(GLenum light, GLenum pname, const GLfloat *params)` |
| 112 | `glClearColorx` | v | `xxxx` | game | `void glClearColorx(GLfixed red, GLfixed green, GLfixed blue, GLfixed alpha)` |
| 124 | `glLogicOp` | v | `u` | game | `void glLogicOp(GLenum opcode)` |
| 125 | `glMultiTexCoord4x` | v | `uxxxx` | game | `void glMultiTexCoord4x(GLenum texture, GLfixed s, GLfixed t, GLfixed r, GLfixed q)` |
| 128 | `glRotatex` | v | `xxxx` | game | `void glRotatex(GLfixed angle, GLfixed x, GLfixed y, GLfixed z)` |
| 135 | `glLoadMatrixf` | v | `p` | game | `void glLoadMatrixf(const GLfloat *m)` |
| 136 | `glTexEnvi` | v | `uui` | game | `void glTexEnvi(GLenum target, GLenum pname, GLint param)` |
| 137 | `glScalef` | v | `fff` | game | `void glScalef(GLfloat x, GLfloat y, GLfloat z)` |
| 138 | `glNormalPointer` | v | `uip` | game | `void glNormalPointer(GLenum type, GLsizei stride, const void *pointer)` |
| 140 | `glTexParameterxv` | v | `uup` | game | `void glTexParameterxv(GLenum target, GLenum pname, const GLfixed *params)` |
| 144 | `glClipPlanex` | v | `up` | game | `void glClipPlanex(GLenum plane, const GLfixed *equation)` |
| 154 | `glPolygonOffsetx` | v | `xx` | game | `void glPolygonOffsetx(GLfixed factor, GLfixed units)` |
| 165 | `glLightx` | v | `uux` | game | `void glLightx(GLenum light, GLenum pname, GLfixed param)` |
| 188 | `glPushMatrix` | v | `` | game | `void glPushMatrix(void)` |
| 190 | `glFrustumf` | v | `ffffff` | game | `void glFrustumf(GLfloat l, GLfloat r, GLfloat b, GLfloat t, GLfloat n, GLfloat f)` |
| 196 | `glOrthox` | v | `xxxxxx` | game | `void glOrthox(GLfixed l, GLfixed r, GLfixed b, GLfixed t, GLfixed n, GLfixed f)` |
| 200 | `glTexEnvxv` | v | `uup` | game | `void glTexEnvxv(GLenum target, GLenum pname, const GLfixed *params)` |
| 201 | `glTranslatex` | v | `xxx` | game | `void glTranslatex(GLfixed x, GLfixed y, GLfixed z)` |
| 206 | `glFogxv` | v | `up` | game | `void glFogxv(GLenum pname, const GLfixed *param)` |
| 210 | `glMultiTexCoord4f` | v | `uffff` | game | `void glMultiTexCoord4f(GLenum target, GLfloat s, GLfloat t, GLfloat r, GLfloat q)` |
| 213 | `glNormal3f` | v | `fff` | game | `void glNormal3f(GLfloat nx, GLfloat ny, GLfloat nz)` |
| 217 | `glRotatef` | v | `ffff` | game | `void glRotatef(GLfloat angle, GLfloat x, GLfloat y, GLfloat z)` |
| 219 | `glLightModelx` | v | `ux` | game | `void glLightModelx(GLenum pname, GLfixed param)` |
| 221 | `glTexEnvf` | v | `uuf` | game | `void glTexEnvf(GLenum target, GLenum pname, GLfloat param)` |
| 222 | `glShadeModel` | v | `u` | game | `void glShadeModel(GLenum mode)` |
| 224 | `glMatrixMode` | v | `u` | game | `void glMatrixMode(GLenum mode)` |
| 230 | `glTexCoordPointer` | v | `iuip` | game | `void glTexCoordPointer(GLint size, GLenum type, GLsizei stride, const void *pointer)` |
| 247 | `glVertexPointer` | v | `iuip` | game | `void glVertexPointer(GLint size, GLenum type, GLsizei stride, const void *pointer)` |
| 248 | `glLightxv` | v | `uup` | game | `void glLightxv(GLenum light, GLenum pname, const GLfixed *params)` |
| 249 | `glLoadMatrixx` | v | `p` | game | `void glLoadMatrixx(const GLfixed *m)` |
| 250 | `glAlphaFuncx` | v | `ux` | game | `void glAlphaFuncx(GLenum func, GLfixed ref)` |
| 255 | `glMaterialx` | v | `uux` | game | `void glMaterialx(GLenum face, GLenum pname, GLfixed param)` |
| 260 | `glFogf` | v | `uf` | game | `void glFogf(GLenum pname, GLfloat param)` |
| 267 | `glColor4x` | v | `xxxx` | game | `void glColor4x(GLfixed red, GLfixed green, GLfixed blue, GLfixed alpha)` |
| 268 | `glPopMatrix` | v | `` | game | `void glPopMatrix(void)` |
| 269 | `glDisableClientState` | v | `u` | game | `void glDisableClientState(GLenum array)` |
| 270 | `glScalex` | v | `xxx` | game | `void glScalex(GLfixed x, GLfixed y, GLfixed z)` |
| 278 | `glAlphaFunc` | v | `uf` | game | `void glAlphaFunc(GLenum func, GLfloat ref)` |
| 285 | `glColorPointer` | v | `iuip` | game | `void glColorPointer(GLint size, GLenum type, GLsizei stride, const void *pointer)` |
| 291 | `glClearDepthx` | v | `x` | game | `void glClearDepthx(GLfixed depth)` |
| 293 | `glMultMatrixf` | v | `p` | game | `void glMultMatrixf(const GLfloat *m)` |
| 300 | `glLightf` | v | `uuf` | game | `void glLightf(GLenum light, GLenum pname, GLfloat param)` |
| 310 | `glTexEnvfv` | v | `uup` | game | `void glTexEnvfv(GLenum target, GLenum pname, const GLfloat *params)` |

## GL ES2/3

| # | função | ret | args | prioridade | notas |
|---|---|---|---|---|---|
| 3 | `glBindFramebuffer` | v | `uu` | game | `void glBindFramebuffer(GLenum target, GLuint framebuffer)` |
| 4 | `glDeleteFramebuffers` | v | `ip` | game | `void glDeleteFramebuffers(GLsizei n, const GLuint *framebuffers)` |
| 5 | `glRenderbufferStorage` | v | `uuii` | game | `void glRenderbufferStorage(GLenum target, GLenum internalformat, GLsizei width, GLsizei height)` |
| 6 | `glIsRenderbuffer` | i | `u` | game | `GLboolean glIsRenderbuffer(GLuint renderbuffer)` |
| 7 | `glCheckFramebufferStatus` | u | `u` | game | `GLenum glCheckFramebufferStatus(GLenum target)` |
| 8 | `glGenRenderbuffers` | v | `ip` | game | `void glGenRenderbuffers(GLsizei n, GLuint *renderbuffers)` |
| 9 | `glGetRenderbufferParameteriv` | v | `uup` | game | `void glGetRenderbufferParameteriv(GLenum target, GLenum pname, GLint *params)` |
| 10 | `glBindRenderbuffer` | v | `uu` | game | `void glBindRenderbuffer(GLenum target, GLuint renderbuffer)` |
| 11 | `glDeleteRenderbuffers` | v | `ip` | game | `void glDeleteRenderbuffers(GLsizei n, const GLuint *renderbuffers)` |
| 12 | `glIsFramebuffer` | i | `u` | game | `GLboolean glIsFramebuffer(GLuint framebuffer)` |
| 13 | `glGenFramebuffers` | v | `ip` | game | `void glGenFramebuffers(GLsizei n, GLuint *framebuffers)` |
| 14 | `glGenerateMipmap` | v | `u` | game | `void glGenerateMipmap(GLenum target)` |
| 15 | `glFramebufferRenderbuffer` | v | `uuuu` | game | `void glFramebufferRenderbuffer(GLenum target, GLenum attachment, GLenum renderbuffertarget, GLuint renderbuffer)` |
| 16 | `glGetFramebufferAttachmentParameteriv` | v | `uuup` | game | `void glGetFramebufferAttachmentParameteriv(GLenum target, GLenum attachment, GLenum pname, GLint *params)` |
| 17 | `glFramebufferTexture2D` | v | `uuuui` | game | `void glFramebufferTexture2D(GLenum target, GLenum attachment, GLenum textarget, GLuint texture, GLint level)` |
| 19 | `glUniform4f` | v | `iffff` | game | `void glUniform4f(GLint location, GLfloat v0, GLfloat v1, GLfloat v2, GLfloat v3)` |
| 21 | `glFramebufferTextureLayer` | v | `uuuii` | game | `void glFramebufferTextureLayer(GLenum target, GLenum attachment, GLuint texture, GLint level, GLint layer)` |
| 22 | `glDeleteProgramPipelines` | v | `ip` | game | `void glDeleteProgramPipelines(GLsizei n, const GLuint *pipelines)` |
| 25 | `glUniform2uiv` | v | `iip` | game | `void glUniform2uiv(GLint location, GLsizei count, const GLuint *value)` |
| 26 | `glHint` | v | `uu` | game | `void glHint(GLenum target, GLenum mode)` |
| 29 | `glUniformMatrix2x4fv` | v | `iiip` | game | `void glUniformMatrix2x4fv(GLint location, GLsizei count, GLboolean transpose, const GLfloat *value)` |
| 30 | `glStencilOp` | v | `uuu` | game | `void glStencilOp(GLenum fail, GLenum zfail, GLenum zpass)` |
| 33 | `glBindBufferBase` | v | `uuu` | game | `void glBindBufferBase(GLenum target, GLuint index, GLuint buffer)` |
| 39 | `glUniform4uiv` | v | `iip` | game | `void glUniform4uiv(GLint location, GLsizei count, const GLuint *value)` |
| 40 | `glDrawElements` | v | `uiup` | game | `void glDrawElements(GLenum mode, GLsizei count, GLenum type, const void *indices)` |
| 42 | `glEndQuery` | v | `u` | game | `void glEndQuery(GLenum target)` |
| 46 | `glEnable` | v | `u` | game | `void glEnable(GLenum cap)` |
| 50 | `glGetBooleanv` | v | `up` | game | `void glGetBooleanv(GLenum pname, GLboolean *data)` |
| 53 | `glTexImage2D` | v | `uiiiiiuup` | game | `void glTexImage2D(GLenum target, GLint level, GLint internalformat, GLsizei width, GLsizei height, GLint border, GLenum format, GLenum type, const void *pixels)` |
| 59 | `glGetShaderiv` | v | `uup` | game | `void glGetShaderiv(GLuint shader, GLenum pname, GLint *params)` |
| 60 | `glDeleteProgram` | v | `u` | game | `void glDeleteProgram(GLuint program)` |
| 63 | `glVertexAttribBinding` | v | `uu` | game | `void glVertexAttribBinding(GLuint attribindex, GLuint bindingindex)` |
| 65 | `glCompressedTexSubImage2D` | v | `uiiiiiuip` | game | `void glCompressedTexSubImage2D(GLenum target, GLint level, GLint xoffset, GLint yoffset, GLsizei width, GLsizei height, GLenum format, GLsizei imageSize, const void *data)` |
| 66 | `glColorMask` | v | `iiii` | game | `void glColorMask(GLboolean red, GLboolean green, GLboolean blue, GLboolean alpha)` |
| 67 | `glFinish` | v | `` | game | `void glFinish(void)` |
| 69 | `glDetachShader` | v | `uu` | game | `void glDetachShader(GLuint program, GLuint shader)` |
| 71 | `glDeleteBuffers` | v | `ip` | game | `void glDeleteBuffers(GLsizei n, const GLuint *buffers)` |
| 73 | `glUniformMatrix4fv` | v | `iiip` | game | `void glUniformMatrix4fv(GLint location, GLsizei count, GLboolean transpose, const GLfloat *value)` |
| 76 | `glUniform2iv` | v | `iip` | game | `void glUniform2iv(GLint location, GLsizei count, const GLint *value)` |
| 77 | `glBufferData` | v | `uipu` | game | `void glBufferData(GLenum target, GLsizeiptr size, const void *data, GLenum usage)` |
| 80 | `glUniform3f` | v | `ifff` | game | `void glUniform3f(GLint location, GLfloat v0, GLfloat v1, GLfloat v2)` |
| 91 | `glUseProgramStages` | v | `uuu` | game | `void glUseProgramStages(GLuint pipeline, GLbitfield stages, GLuint program)` |
| 93 | `glEnableVertexAttribArray` | v | `u` | game | `void glEnableVertexAttribArray(GLuint index)` |
| 94 | `glClearStencil` | v | `i` | game | `void glClearStencil(GLint s)` |
| 95 | `glBindSampler` | v | `uu` | game | `void glBindSampler(GLuint unit, GLuint sampler)` |
| 96 | `glGenQueries` | v | `ip` | game | `void glGenQueries(GLsizei n, GLuint *ids)` |
| 97 | `glTexParameteriv` | v | `uup` | game | `void glTexParameteriv(GLenum target, GLenum pname, const GLint *params)` |
| 100 | `glGetFloatv` | v | `up` | game | `void glGetFloatv(GLenum pname, GLfloat *data)` |
| 101 | `glUseProgram` | v | `u` | game | `void glUseProgram(GLuint program)` |
| 102 | `glBindBuffer` | v | `uu` | game | `void glBindBuffer(GLenum target, GLuint buffer)` |
| 107 | `glDepthFunc` | v | `u` | game | `void glDepthFunc(GLenum func)` |
| 108 | `glUniform1iv` | v | `iip` | game | `void glUniform1iv(GLint location, GLsizei count, const GLint *value)` |
| 113 | `glGetQueryObjectuiv` | v | `uup` | game | `void glGetQueryObjectuiv(GLuint id, GLenum pname, GLuint *params)` |
| 115 | `glScissor` | v | `iiii` | game | `void glScissor(GLint x, GLint y, GLsizei width, GLsizei height)` |
| 116 | `glUniformMatrix3x4fv` | v | `iiip` | game | `void glUniformMatrix3x4fv(GLint location, GLsizei count, GLboolean transpose, const GLfloat *value)` |
| 117 | `glTexParameteri` | v | `uui` | game | `void glTexParameteri(GLenum target, GLenum pname, GLint param)` |
| 121 | `glSamplerParameterfv` | v | `uup` | game | `void glSamplerParameterfv(GLuint sampler, GLenum pname, const GLfloat *param)` |
| 123 | `glClearDepthf` | v | `f` | game | `void glClearDepthf(GLfloat d)` |
| 126 | `glActiveShaderProgram` | v | `uu` | game | `void glActiveShaderProgram(GLuint pipeline, GLuint program)` |
| 127 | `glTexImage3D` | v | `uiiiiiiuup` | game | `void glTexImage3D(GLenum target, GLint level, GLint internalformat, GLsizei width, GLsizei height, GLsizei depth, GLint border, GLenum format, GLenum type, const void *pixels)` |
| 129 | `glDeleteQueries` | v | `ip` | game | `void glDeleteQueries(GLsizei n, const GLuint *ids)` |
| 131 | `glSamplerParameteriv` | v | `uup` | game | `void glSamplerParameteriv(GLuint sampler, GLenum pname, const GLint *param)` |
| 134 | `glCreateProgram` | u | `` | game | `GLuint glCreateProgram(void)` |
| 141 | `glCompressedTexSubImage3D` | v | `uiiiiiiiuip` | game | `void glCompressedTexSubImage3D(GLenum target, GLint level, GLint xoffset, GLint yoffset, GLint zoffset, GLsizei width, GLsizei height, GLsizei depth, GLenum format, GLsizei imageSize, const void *data)` |
| 142 | `glUniform1uiv` | v | `iip` | game | `void glUniform1uiv(GLint location, GLsizei count, const GLuint *value)` |
| 147 | `glGetQueryiv` | v | `uup` | game | `void glGetQueryiv(GLenum target, GLenum pname, GLint *params)` |
| 148 | `glBindTexture` | v | `uu` | game | `void glBindTexture(GLenum target, GLuint texture)` |
| 149 | `glViewport` | v | `iiii` | game | `void glViewport(GLint x, GLint y, GLsizei width, GLsizei height)` |
| 150 | `glStencilOpSeparate` | v | `uuuu` | game | `void glStencilOpSeparate(GLenum face, GLenum sfail, GLenum dpfail, GLenum dppass)` |
| 153 | `glCreateShader` | u | `u` | game | `GLuint glCreateShader(GLenum type)` |
| 155 | `glGenVertexArrays` | v | `ip` | game | `void glGenVertexArrays(GLsizei n, GLuint *arrays)` |
| 156 | `glGetShaderInfoLog` | v | `uipp` | game | `void glGetShaderInfoLog(GLuint shader, GLsizei bufSize, GLsizei *length, GLchar *infoLog)` |
| 160 | `glLinkProgram` | v | `u` | game | `void glLinkProgram(GLuint program)` |
| 161 | `glCompressedTexImage2D` | v | `uiuiiiip` | game | `void glCompressedTexImage2D(GLenum target, GLint level, GLenum internalformat, GLsizei width, GLsizei height, GLint border, GLsizei imageSize, const void *data)` |
| 162 | `glGetIntegerv` | v | `up` | game | `void glGetIntegerv(GLenum pname, GLint *data)` |
| 163 | `glVertexBindingDivisor` | v | `uu` | game | `void glVertexBindingDivisor(GLuint bindingindex, GLuint divisor)` |
| 166 | `glBlendColor` | v | `ffff` | game | `void glBlendColor(GLfloat red, GLfloat green, GLfloat blue, GLfloat alpha)` |
| 168 | `glCullFace` | v | `u` | game | `void glCullFace(GLenum mode)` |
| 171 | `glGetUniformLocation` | i | `us` | game | `GLint glGetUniformLocation(GLuint program, const GLchar *name)` |
| 172 | `glCompileShader` | v | `u` | game | `void glCompileShader(GLuint shader)` |
| 173 | `glUniformMatrix2x3fv` | v | `iiip` | game | `void glUniformMatrix2x3fv(GLint location, GLsizei count, GLboolean transpose, const GLfloat *value)` |
| 174 | `glDeleteShader` | v | `u` | game | `void glDeleteShader(GLuint shader)` |
| 177 | `glGetAttribLocation` | i | `us` | game | `GLint glGetAttribLocation(GLuint program, const GLchar *name)` |
| 178 | `glBlendFuncSeparate` | v | `uuuu` | game | `void glBlendFuncSeparate(GLenum sfactorRGB, GLenum dfactorRGB, GLenum sfactorAlpha, GLenum dfactorAlpha)` |
| 179 | `glUniform2fv` | v | `iip` | game | `void glUniform2fv(GLint location, GLsizei count, const GLfloat *value)` |
| 180 | `glGenProgramPipelines` | v | `ip` | game | `void glGenProgramPipelines(GLsizei n, GLuint *pipelines)` |
| 183 | `glStencilFunc` | v | `uiu` | game | `void glStencilFunc(GLenum func, GLint ref, GLuint mask)` |
| 184 | `glUniform3fv` | v | `iip` | game | `void glUniform3fv(GLint location, GLsizei count, const GLfloat *value)` |
| 186 | `glUniform2f` | v | `iff` | game | `void glUniform2f(GLint location, GLfloat v0, GLfloat v1)` |
| 189 | `glGenTextures` | v | `ip` | game | `void glGenTextures(GLsizei n, GLuint *textures)` |
| 192 | `glDrawArrays` | v | `uii` | game | `void glDrawArrays(GLenum mode, GLint first, GLsizei count)` |
| 193 | `glStencilMaskSeparate` | v | `uu` | game | `void glStencilMaskSeparate(GLenum face, GLuint mask)` |
| 194 | `glUniformMatrix4x2fv` | v | `iiip` | game | `void glUniformMatrix4x2fv(GLint location, GLsizei count, GLboolean transpose, const GLfloat *value)` |
| 195 | `glPolygonOffset` | v | `ff` | game | `void glPolygonOffset(GLfloat factor, GLfloat units)` |
| 198 | `glShaderBinary` | v | `ipupi` | game | `void glShaderBinary(GLsizei count, const GLuint *shaders, GLenum binaryFormat, const void *binary, GLsizei length)` |
| 199 | `glUniformMatrix4x3fv` | v | `iiip` | game | `void glUniformMatrix4x3fv(GLint location, GLsizei count, GLboolean transpose, const GLfloat *value)` |
| 203 | `glUniform3uiv` | v | `iip` | game | `void glUniform3uiv(GLint location, GLsizei count, const GLuint *value)` |
| 204 | `glBeginQuery` | v | `uu` | game | `void glBeginQuery(GLenum target, GLuint id)` |
| 205 | `glTexStorage2D` | v | `uiuii` | game | `void glTexStorage2D(GLenum target, GLsizei levels, GLenum internalformat, GLsizei width, GLsizei height)` |
| 208 | `glTexSubImage3D` | v | `uiiiiiiiuup` | game | `void glTexSubImage3D(GLenum target, GLint level, GLint xoffset, GLint yoffset, GLint zoffset, GLsizei width, GLsizei height, GLsizei depth, GLenum format, GLenum type, const void *pixels)` |
| 209 | `glIsEnabled` | i | `u` | game | `GLboolean glIsEnabled(GLenum cap)` |
| 215 | `glGetShaderSource` | v | `uipp` | game | `void glGetShaderSource(GLuint shader, GLsizei bufSize, GLsizei *length, GLchar *source)` |
| 216 | `glVertexAttribIFormat` | v | `uiuu` | game | `void glVertexAttribIFormat(GLuint attribindex, GLint size, GLenum type, GLuint relativeoffset)` |
| 218 | `glStencilMask` | v | `u` | game | `void glStencilMask(GLuint mask)` |
| 220 | `glClear` | v | `u` | game | `void glClear(GLbitfield mask)` |
| 223 | `glIsQuery` | i | `u` | game | `GLboolean glIsQuery(GLuint id)` |
| 227 | `glGetActiveUniform` | v | `uuipppp` | game | `void glGetActiveUniform(GLuint program, GLuint index, GLsizei bufSize, GLsizei *length, GLint *size, GLenum *type, GLchar *name)` |
| 229 | `glTransformFeedbackVaryings` | v | `uipu` | game | `void glTransformFeedbackVaryings(GLuint program, GLsizei count, const GLchar *const*varyings, GLenum bufferMode)` |
| 232 | `glStencilFuncSeparate` | v | `uuiu` | game | `void glStencilFuncSeparate(GLenum face, GLenum func, GLint ref, GLuint mask)` |
| 233 | `glDisable` | v | `u` | game | `void glDisable(GLenum cap)` |
| 235 | `glBindVertexArray` | v | `u` | game | `void glBindVertexArray(GLuint array)` |
| 236 | `glGetProgramiv` | v | `uup` | game | `void glGetProgramiv(GLuint program, GLenum pname, GLint *params)` |
| 237 | `glTexStorage2DMultisample` | v | `uiuiii` | game | `void glTexStorage2DMultisample(GLenum target, GLsizei samples, GLenum internalformat, GLsizei width, GLsizei height, GLboolean fixedsamplelocations)` |
| 239 | `glBindVertexBuffer` | v | `uuii` | game | `void glBindVertexBuffer(GLuint bindingindex, GLuint buffer, GLintptr offset, GLsizei stride)` |
| 240 | `glUniformMatrix3x2fv` | v | `iiip` | game | `void glUniformMatrix3x2fv(GLint location, GLsizei count, GLboolean transpose, const GLfloat *value)` |
| 241 | `glGetProgramInfoLog` | v | `uipp` | game | `void glGetProgramInfoLog(GLuint program, GLsizei bufSize, GLsizei *length, GLchar *infoLog)` |
| 243 | `glUniform1i` | v | `ii` | game | `void glUniform1i(GLint location, GLint v0)` |
| 245 | `glBindBufferRange` | v | `uuuii` | game | `void glBindBufferRange(GLenum target, GLuint index, GLuint buffer, GLintptr offset, GLsizeiptr size)` |
| 246 | `glLineWidth` | v | `f` | game | `void glLineWidth(GLfloat width)` |
| 252 | `glReadPixels` | v | `iiiiuup` | game | `void glReadPixels(GLint x, GLint y, GLsizei width, GLsizei height, GLenum format, GLenum type, void *pixels)` |
| 253 | `glGetError` | u | `` | game | `GLenum glGetError(void)` |
| 254 | `glCompressedTexImage3D` | v | `uiuiiiiip` | game | `void glCompressedTexImage3D(GLenum target, GLint level, GLenum internalformat, GLsizei width, GLsizei height, GLsizei depth, GLint border, GLsizei imageSize, const void *data)` |
| 256 | `glAttachShader` | v | `uu` | game | `void glAttachShader(GLuint program, GLuint shader)` |
| 257 | `glValidateProgram` | v | `u` | game | `void glValidateProgram(GLuint program)` |
| 261 | `glVertexAttribFormat` | v | `uiuiu` | game | `void glVertexAttribFormat(GLuint attribindex, GLint size, GLenum type, GLboolean normalized, GLuint relativeoffset)` |
| 262 | `glDisableVertexAttribArray` | v | `u` | game | `void glDisableVertexAttribArray(GLuint index)` |
| 264 | `glDeleteVertexArrays` | v | `ip` | game | `void glDeleteVertexArrays(GLsizei n, const GLuint *arrays)` |
| 271 | `glVertexAttribIPointer` | v | `uiuip` | game | `void glVertexAttribIPointer(GLuint index, GLint size, GLenum type, GLsizei stride, const void *pointer)` |
| 272 | `glSampleMaski` | v | `uu` | game | `void glSampleMaski(GLuint maskNumber, GLbitfield mask)` |
| 273 | `glBufferSubData` | v | `uiip` | game | `void glBufferSubData(GLenum target, GLintptr offset, GLsizeiptr size, const void *data)` |
| 274 | `glRenderbufferStorageMultisample` | v | `uiuii` | game | `void glRenderbufferStorageMultisample(GLenum target, GLsizei samples, GLenum internalformat, GLsizei width, GLsizei height)` |
| 277 | `glBindTransformFeedback` | v | `uu` | game | `void glBindTransformFeedback(GLenum target, GLuint id)` |
| 279 | `glFrontFace` | v | `u` | game | `void glFrontFace(GLenum mode)` |
| 281 | `glUniform3iv` | v | `iip` | game | `void glUniform3iv(GLint location, GLsizei count, const GLint *value)` |
| 282 | `glClearColor` | v | `ffff` | game | `void glClearColor(GLfloat red, GLfloat green, GLfloat blue, GLfloat alpha)` |
| 283 | `glDepthMask` | v | `i` | game | `void glDepthMask(GLboolean flag)` |
| 286 | `glBindProgramPipeline` | v | `u` | game | `void glBindProgramPipeline(GLuint pipeline)` |
| 287 | `glPixelStorei` | v | `ui` | game | `void glPixelStorei(GLenum pname, GLint param)` |
| 288 | `glVertexAttribPointer` | v | `uiuiip` | game | `void glVertexAttribPointer(GLuint index, GLint size, GLenum type, GLboolean normalized, GLsizei stride, const void *pointer)` |
| 289 | `glUniform4fv` | v | `iip` | game | `void glUniform4fv(GLint location, GLsizei count, const GLfloat *value)` |
| 290 | `glBlendFunc` | v | `uu` | game | `void glBlendFunc(GLenum sfactor, GLenum dfactor)` |
| 292 | `glDrawBuffers` | v | `ip` | game | `void glDrawBuffers(GLsizei n, const GLenum *bufs)` |
| 295 | `glVertexAttribDivisor` | v | `uu` | game | `void glVertexAttribDivisor(GLuint index, GLuint divisor)` |
| 297 | `glTexStorage3D` | v | `uiuiii` | game | `void glTexStorage3D(GLenum target, GLsizei levels, GLenum internalformat, GLsizei width, GLsizei height, GLsizei depth)` |
| 298 | `glTexSubImage2D` | v | `uiiiiiuup` | game | `void glTexSubImage2D(GLenum target, GLint level, GLint xoffset, GLint yoffset, GLsizei width, GLsizei height, GLenum format, GLenum type, const void *pixels)` |
| 304 | `glBindImageTexture` | v | `uuiiiuu` | game | `void glBindImageTexture(GLuint unit, GLuint texture, GLint level, GLboolean layered, GLint layer, GLenum access, GLenum format)` |
| 305 | `glTexParameterfv` | v | `uup` | game | `void glTexParameterfv(GLenum target, GLenum pname, const GLfloat *params)` |
| 306 | `glReadBuffer` | v | `u` | game | `void glReadBuffer(GLenum src)` |
| 307 | `glDeleteTextures` | v | `ip` | game | `void glDeleteTextures(GLsizei n, const GLuint *textures)` |
| 311 | `glDeleteSamplers` | v | `ip` | game | `void glDeleteSamplers(GLsizei count, const GLuint *samplers)` |
| 313 | `glUniform4iv` | v | `iip` | game | `void glUniform4iv(GLint location, GLsizei count, const GLint *value)` |
| 314 | `glUniformMatrix3fv` | v | `iiip` | game | `void glUniformMatrix3fv(GLint location, GLsizei count, GLboolean transpose, const GLfloat *value)` |
| 316 | `glFramebufferParameteri` | v | `uui` | game | `void glFramebufferParameteri(GLenum target, GLenum pname, GLint param)` |
| 317 | `glShaderSource` | v | `uipp` | game | `void glShaderSource(GLuint shader, GLsizei count, const GLchar *const*string, const GLint *length)` |
| 318 | `glDepthRangef` | v | `ff` | game | `void glDepthRangef(GLfloat n, GLfloat f)` |
| 320 | `glUniformMatrix2fv` | v | `iiip` | game | `void glUniformMatrix2fv(GLint location, GLsizei count, GLboolean transpose, const GLfloat *value)` |
| 322 | `glUniform1fv` | v | `iip` | game | `void glUniform1fv(GLint location, GLsizei count, const GLfloat *value)` |
| 324 | `glBlendEquationSeparate` | v | `uu` | game | `void glBlendEquationSeparate(GLenum modeRGB, GLenum modeAlpha)` |
| 325 | `glUniform1f` | v | `if` | game | `void glUniform1f(GLint location, GLfloat v0)` |
| 327 | `glActiveTexture` | v | `u` | game | `void glActiveTexture(GLenum texture)` |
| 331 | `glGenBuffers` | v | `ip` | game | `void glGenBuffers(GLsizei n, GLuint *buffers)` |
| 332 | `glGetString` | p | `u` | game | `const GLubyte * glGetString(GLenum name)` |
| 333 | `glBindAttribLocation` | v | `uus` | game | `void glBindAttribLocation(GLuint program, GLuint index, const GLchar *name)` |

## Keyboard

| # | função | ret | args | prioridade | notas |
|---|---|---|---|---|---|
| 139 | `s3eKeyboardGetState` | i | `u` | game | Back = Esc |
| 231 | `s3eKeyboardSetInt` | i | `ui` | game |  |
| 242 | `s3eKeyboardRegister` | i | `upp` | game |  |

## Memory

| # | função | ret | args | prioridade | notas |
|---|---|---|---|---|---|
| 0 | `s3eMallocBase` | p | `u` | boot | malloc do heap guest |
| 1 | `s3eReallocBase` | p | `pu` | boot |  |
| 2 | `s3eFreeBase` | v | `p` | boot |  |
| 32 | `s3eMemoryHeapCreate` | i | `u` | boot | cria heap N (MemSizeN do ICF) |
| 47 | `s3eMemorySetUserMemMgr` | i | `p` | boot | struct de callbacks malloc/realloc/free do jogo |
| 98 | `s3eMemorySetInt` | i | `ui` | boot | S3E_MEMORY_HEAP = heap ativo |
| 302 | `s3eMemoryGetInt` | i | `u` | boot | S3E_MEMORY_SIZE/FREE/USED/LFB/HEAP |

## Pointer

| # | função | ret | args | prioridade | notas |
|---|---|---|---|---|---|
| 104 | `s3ePointerGetY` | i | `` | game |  |
| 187 | `s3ePointerRegister` | i | `upp` | game | BUTTON/MOTION/TOUCH/TOUCH_MOTION |
| 197 | `s3ePointerSetInt` | i | `ui` | game |  |
| 328 | `s3ePointerUpdate` | v | `` | boot |  |
| 330 | `s3ePointerGetX` | i | `` | game |  |

## Socket

| # | função | ret | args | prioridade | notas |
|---|---|---|---|---|---|
| 191 | `s3eSocketClose` | i | `p` | ignore | rede |

## Sound

| # | função | ret | args | prioridade | notas |
|---|---|---|---|---|---|
| 70 | `s3eSoundGetInt` | i | `u` | game | NUM_CHANNELS, OUTPUT_FREQ... |
| 89 | `s3eSoundGetFreeChannel` | i | `` | game |  |
| 90 | `s3eSoundChannelSetInt` | i | `iui` | game | VOLUME/PITCH |
| 151 | `s3eSoundChannelPlay` | i | `ipii` | game | (ch, int16* samples, nsamples, repeat, loopfrom) — 5º na pilha |
| 244 | `s3eSoundChannelStop` | i | `i` | game |  |
| 259 | `s3eSoundChannelUnRegister` | i | `iu` | game |  |

## Surface

| # | função | ret | args | prioridade | notas |
|---|---|---|---|---|---|
| 43 | `s3eSurfaceShow` | v | `` | boot |  |
| 207 | `s3eSurfaceGetInt` | i | `u` | boot | WIDTH/HEIGHT/PITCH/PIXEL_TYPE/BLIT_DIRECTION... |
| 211 | `s3eSurfacePtr` | p | `` | boot | framebuffer de software (splash do loader) |
| 238 | `s3eSurfaceUnRegister` | i | `up` | boot |  |
| 275 | `s3eSurfaceSetup` | i | `iiip` | game |  |
| 303 | `s3eSurfaceRegister` | i | `upp` | boot | S3E_SURFACE_SCREENSIZE (resize/rotação) |

## Timer

| # | função | ret | args | prioridade | notas |
|---|---|---|---|---|---|
| 83 | `s3eTimerSetTimer` | i | `upp` | game | callback guest |
| 120 | `s3eTimerGetUTC` | l | `` | boot | uint64 ms desde epoch |
| 294 | `s3eTimerGetMs` | l | `` | boot | uint64 ms |
| 312 | `s3eTimerGetLocaltimeOffset` | l | `p` | game |  |
