#include "render.h"

#include "array.h"
#include "init.h"
#include "matrix.h"

void push_hit() {
    // push current hit to hit list, and re-init current hit
    if (glstate->selectbuf.hit) {
        if (!glstate->selectbuf.overflow) {
			// ★Seashore(Bug2 评审偏差②)：命中记录深度改为真 GL 窗口语义 windowZ=(z_ndc+1)/2、
			// 存 int(windowZ*2^31)（zmin≤zmax，越界钳位），移除上游「按整轮范围归一化」的私有 hack——
			// 通用应用会消费 z，不能依赖「MC 恰好丢弃 z 字」。
			GLfloat z0 = (glstate->selectbuf.zmin + 1.0f) * 0.5f;
			GLfloat z1 = (glstate->selectbuf.zmax + 1.0f) * 0.5f;
			if (z0 < 0.0f) z0 = 0.0f; else if (z0 > 1.0f) z0 = 1.0f;
			if (z1 < 0.0f) z1 = 0.0f; else if (z1 > 1.0f) z1 = 1.0f;
			if (z0 > z1) { GLfloat t = z0; z0 = z1; z1 = t; }
            int tocopy = glstate->namestack.top + 3;
            if (tocopy+glstate->selectbuf.pos > glstate->selectbuf.size) {
                glstate->selectbuf.overflow = 1;
                tocopy = glstate->selectbuf.size - glstate->selectbuf.pos;
            }
            if(tocopy>0)
                glstate->selectbuf.buffer[glstate->selectbuf.pos+0] = glstate->namestack.top;
            if(tocopy>1)
                glstate->selectbuf.buffer[glstate->selectbuf.pos+1] = (unsigned int)(z0 * INT_MAX );
            if(tocopy>2)
                glstate->selectbuf.buffer[glstate->selectbuf.pos+2] = (unsigned int)(z1 * INT_MAX );
            if(tocopy>3)
                memcpy(glstate->selectbuf.buffer + glstate->selectbuf.pos + 3, glstate->namestack.names, (tocopy-3) * sizeof(GLuint));

            glstate->selectbuf.count++;
            glstate->selectbuf.pos += tocopy;
        }
        glstate->selectbuf.hit = 0;
    }
    glstate->selectbuf.zmin = 1e10f;
    glstate->selectbuf.zmax = -1e10f;
    glstate->selectbuf.zminoverall = 1e10f;
    glstate->selectbuf.zmaxoverall = -1e10f;
}


GLint APIENTRY_GL4ES gl4es_glRenderMode(GLenum mode) {
	if(glstate->list.compiling) {errorShim(GL_INVALID_OPERATION); return 0;}
	FLUSH_BEGINEND;

	int ret = 0;
    if ((mode==GL_SELECT) || (mode==GL_RENDER)) {  // missing GL_FEEDBACK
        noerrorShim();
    } else {
        errorShim(GL_INVALID_ENUM);
        return 0;
    }
	if (glstate->render_mode == GL_SELECT) {
        push_hit();
		ret = glstate->selectbuf.count;
    }
	if (mode == GL_SELECT) {
		if (glstate->selectbuf.buffer == NULL)	{// error, cannot use Select Mode without select buffer
            errorShim(GL_INVALID_OPERATION);
			return 0;
        }
		glstate->selectbuf.count = 0;
        glstate->selectbuf.pos = 0;
        glstate->selectbuf.overflow = 0;
        glstate->selectbuf.zmin = 1e10f;
        glstate->selectbuf.zmax = -1e10f;
		glstate->selectbuf.zminoverall = 1e10f;
		glstate->selectbuf.zmaxoverall = -1e10f;
        glstate->selectbuf.hit = 0;
	}
    
	glstate->render_mode = mode;
	return ret;
}

void APIENTRY_GL4ES gl4es_glInitNames(void) {
	if(glstate->list.active) {
		NewStage(glstate->list.active, STAGE_RENDER);
		glstate->list.active->render_op = 1;
		return;
	}
	//TODO list stuffs
	if (glstate->namestack.names == 0) {
		glstate->namestack.names = (GLuint*)malloc(1024*sizeof(GLuint));
	}
	glstate->namestack.top = 0;
    noerrorShim();
}

void APIENTRY_GL4ES gl4es_glPopName(void) {
	FLUSH_BEGINEND;
	if(glstate->list.active) {
		NewStage(glstate->list.active, STAGE_RENDER);
		glstate->list.active->render_op = 2;
		return;
	}
    noerrorShim();
	if (glstate->render_mode != GL_SELECT)
		return;
    push_hit();
	if (glstate->namestack.top>0)
		glstate->namestack.top--;
    else
        errorShim(GL_STACK_UNDERFLOW);
}

void APIENTRY_GL4ES gl4es_glPushName(GLuint name) {
	FLUSH_BEGINEND;
	if(glstate->list.active) {
		NewStage(glstate->list.active, STAGE_RENDER);
		glstate->list.active->render_op = 3;
		glstate->list.active->render_arg = name;
		return;
	}
    noerrorShim();
	if (glstate->render_mode != GL_SELECT)
		return;
	if (glstate->namestack.names==0)
		return;
    push_hit();
	if (glstate->namestack.top < 1024) {
		glstate->namestack.names[glstate->namestack.top++] = name;
	}
}

void APIENTRY_GL4ES gl4es_glLoadName(GLuint name) {
	FLUSH_BEGINEND;
	if(glstate->list.active) {
		NewStage(glstate->list.active, STAGE_RENDER);
		glstate->list.active->render_op = 4;
		glstate->list.active->render_arg = name;
		return;
	}
    noerrorShim();
	if (glstate->render_mode != GL_SELECT)
		return;
	if (glstate->namestack.names == 0)
		return;
    push_hit();
    if (glstate->namestack.top == 0)
        return;
    glstate->namestack.names[glstate->namestack.top-1] = name;
}

void APIENTRY_GL4ES gl4es_glSelectBuffer(GLsizei size, GLuint *buffer) {
    FLUSH_BEGINEND;
		
    noerrorShim();
	glstate->selectbuf.buffer = buffer;
	glstate->selectbuf.size = size;
}

void select_transform(GLfloat *a) {
	/*
	 Transform a[3] using projection and modelview matrix.
	 Keeps the homogeneous component in a[3] (clip space); the viewscreen tests
	 do the w gating and the division, so points behind the near plane (w<=0)
	 cannot flip sign and fake their way into the pick window (Bug2).
	*/
	vector_matrix(a, getMVPMat(), a);
}

GLboolean select_point_in_viewscreen(const GLfloat *a) {
	/* 
	 Return True is point is inside the Viewport (NDC cube: x,y,z in (-1,1)).
	 Real GL clipping rejects w<=0 (behind the near plane) and clips the depth band.
	*/
    if (a[3]<=0.0f)
	 return false;
    GLfloat x = a[0]/a[3], y = a[1]/a[3], z = a[2]/a[3];
    if (x>-1.0 && x<1.0 && y>-1.0 && y<1.0 && z>-1.0 && z<1.0) {
	 return true;
    }
    return false;

}

GLboolean select_segment_in_viewscreen(const GLfloat *a, const GLfloat *b) {
	/*
	 Return True if the segment overlaps the NDC cube (-1..1)^3, False if fully
	 outside. ★Seashore(Bug2 评审偏差①③)：对齐真 GL——先对 w=0 做近平面裁剪
	 （跨近平面的段保留可见部分再测，而非整段拒绝；通用应用近旁有几何是常态），
	 再用三维 Liang-Barsky 补上 z 带约束（原实现只测 x,y，整段在远/近平面外的
	 NDC 投影可穿框假命中）。
	*/
	const GLfloat EPS = 1e-4f;
	GLfloat pa[4], pb[4];
	memcpy(pa, a, sizeof(pa));
	memcpy(pb, b, sizeof(pb));
	if (pa[3] <= EPS && pb[3] <= EPS) return false;
	if (pa[3] <= EPS || pb[3] <= EPS) {
		// 把 w<=0 的端点沿段插值推到 w=EPS（近平面侧），消除 NDC 的 w 翻号断点
		int ia = (pa[3] <= EPS);
		GLfloat *p = ia ? pa : pb;
		const GLfloat *q = ia ? pb : pa;
		GLfloat t = (EPS - p[3]) / (q[3] - p[3]);
		for (int k = 0; k < 4; k++) p[k] += (q[k] - p[k]) * t;
	}
	GLfloat na[4] = {pa[0]/pa[3], pa[1]/pa[3], pa[2]/pa[3], 1.0f};
	GLfloat nb[4] = {pb[0]/pb[3], pb[1]/pb[3], pb[2]/pb[3], 1.0f};
	// Fast either point inside viewport
	if (select_point_in_viewscreen(na)) return true;
	if (select_point_in_viewscreen(nb)) return true;
	// Using Liang-Barsky algorithm against the NDC cube (x, y AND z slabs)
	GLfloat v[3] = {nb[0]-na[0], nb[1]-na[1], nb[2]-na[2]};
	GLfloat p[6] = {-v[0], v[0], -v[1], v[1], -v[2], v[2]};
	GLfloat q[6] = {na[0] + 1.0f, 1.0f - na[0], na[1] + 1.0f, 1.0f - na[1], na[2] + 1.0f, 1.0f - na[2]};
	GLfloat u1 = 0.0f;
	GLfloat u2 = 1.0f;

	for (int i=0; i<6; i++) {
		if (p[i] == 0.0f) {
			if (q[i]<0.0f)
				return false;
		} else {
			GLfloat t =q[i] / p[i];
			if (p[i]<0.0) { 
                if(t>u2) return false;
                else if(u1<t)
                    u1 = t;
            }
			else if (p[i]>0.0) {
                if(t<u1) return false;
                else if (u2>t)
                    u2 = t;
            }
		}
	}
	return true;
}

GLboolean select_triangle_in_viewscreen(const GLfloat *a, const GLfloat *b, const GLfloat *c) {
	/*
	 Return True if the triangle overlaps the NDC cube (fully inside, crossing, or
	 containing it). ★Seashore(Bug2 评审偏差①③)：先对 w=0 做 Sutherland-Hodgman 近裁剪
	 （真 GL 会裁出可见多边形继续测；跨近平面三角不再整块拒），得 3~4 顶点，
	 边测走带 z 约束的三维 Liang-Barsky；「屏含于三角」补 z 带门（x,y 覆盖但
	 整体在 ±z 带外的三角不再假命中）。
	*/
	const GLfloat EPS = 1e-4f;
	const GLfloat *v[3] = {a, b, c};
	GLfloat out[4][4];
	int n = 0;
	for (int i = 0; i < 3; i++) {
		const GLfloat *cur = v[i];
		const GLfloat *nxt = v[(i + 1) % 3];
		int cin = (cur[3] > EPS), nin = (nxt[3] > EPS);
		if (cin && n < 4) { memcpy(out[n], cur, sizeof(GLfloat) * 4); n++; }
		if (cin != nin && n < 4) {
			GLfloat t = (EPS - cur[3]) / (nxt[3] - cur[3]);
			for (int k = 0; k < 4; k++) out[n][k] = cur[k] + (nxt[k] - cur[k]) * t;
			n++;
		}
	}
	if (n < 3) return false;
	// 投到 NDC（裁剪后 w>EPS>0）
	for (int i = 0; i < n; i++) {
		out[i][0] /= out[i][3]; out[i][1] /= out[i][3]; out[i][2] /= out[i][3]; out[i][3] = 1.0f;
	}
	// 边与立方体盒相交测试（含 z 带）
	for (int i = 0; i < n; i++)
		if (select_segment_in_viewscreen(out[i], out[(i + 1) % n])) return true;

	// 屏盒是否整个落在裁剪后多边形内（四边形拆两个三角形）
	GLfloat zlo = out[0][2], zhi = out[0][2];
	for (int i = 1; i < n; i++) {
		if (out[i][2] < zlo) zlo = out[i][2];
		if (out[i][2] > zhi) zhi = out[i][2];
	}
	if (zhi < -1.0f || zlo > 1.0f) return false;   // z 带门
	#define sign(p1, p2, p3) (p1[0]-p3[0])*(p2[1]-p3[1])-(p2[0]-p3[0])*(p1[1]-p3[1])
	for (int t = 0; t < n - 2; t++) {
		const GLfloat *t0 = out[0], *t1 = out[t+1], *t2 = out[t+2];
		for (int i=0; i<4; i++) {
			GLboolean b1,b2,b3;
			GLfloat pt[4];
			// ★Seashore: 修正上游枚举缺陷——原 (i%2, i>2) 只覆盖 3 个盒角（缺 (-1,-1)）
			pt[0] = (i%2)?+1.0f:-1.0f;
			pt[1] = (i/2)?+1.0f:-1.0f;
			pt[2] = 0.0f; pt[3] = 1.0f;
			b1 = (sign(pt, t0, t1))<0.0f;
			b2 = (sign(pt, t1, t2))<0.0f;
			b3 = (sign(pt, t2, t0))<0.0f;
			if ((b1==b2) && (b2==b3))
				return true;
		}
	}
	#undef sign

	return false;
}

static void FASTMATH ZMinMax(GLfloat *zmin, GLfloat *zmax, GLfloat *vtx) {
	// Homogeneous clip coords: depth is z/w, and w<=0 has no valid window depth.
	if (vtx[3]<=0.0f) return;
	GLfloat z = vtx[2]/vtx[3];
	if (z<*zmin) *zmin=z;
	if (z>*zmax) *zmax=z;
}


void select_glDrawArrays(const vertexattrib_t* vtx, GLenum mode, GLuint first, GLuint count) {
	if (count == 0) return;
	if (vtx->pointer == NULL) return;
	if (glstate->selectbuf.buffer == NULL) return;
	GLfloat *vert = copy_gl_array(vtx->pointer, vtx->type, 
			vtx->size, vtx->stride,
			GL_FLOAT, 4, 0, count+first, NULL);
	// ★Seashore(Bug2 根因)：copy_gl_array 把 width 之外的分量补 0，而位置向量的 GL 语义是
	// size<4 时 w=1（见 copy_gl_array_texcoord 对 j==3 的处理）。w=0 会让 vector_matrix 的
	// 平移列 a3·m[12..14] 整项清零，select 变换退化成 P·R·v → 假命中/全拒。补回 w=1。
	if (vtx->size < 4)
		for (int i=0; i<count+first; i++) vert[i*4+3] = 1.0f;
	GLfloat zmin=1e10f, zmax=-1e10f;
	int found = 0;

	#define FOUND()	{ 				\
		found = 1;					\
		glstate->selectbuf.hit = 1; \
	}

    // transform the points
	for (int i=first; i<count+first; i++) {
		select_transform(vert+i*4);
		ZMinMax(&glstate->selectbuf.zminoverall, &glstate->selectbuf.zmaxoverall, vert+i*4);
    }
    // intersect with screen now
    GLfloat *vert2 = vert + first*4;
	for (int i=0; i<count; i++) {
		switch (mode) {
			case GL_POINTS:
				if (select_point_in_viewscreen(vert2+i*4)) {
					ZMinMax(&zmin, &zmax, vert+i*4);
					FOUND();
				}
				break;
			case GL_LINES:
				if (i%2==1) {
					if (select_segment_in_viewscreen(vert2+(i-1)*4, vert2+i*4)) {
						ZMinMax(&zmin, &zmax, vert+(i-1)*4);
						ZMinMax(&zmin, &zmax, vert+i*4);
						FOUND();
					}
				}
				break;
			case GL_LINE_STRIP:
			case GL_LINE_LOOP:		//FIXME: the last "loop" segment is missing here
				if (i>0) {
					if (select_segment_in_viewscreen(vert2+(i-1)*4, vert2+i*4)) {
						ZMinMax(&zmin, &zmax, vert+(i-1)*4);
						ZMinMax(&zmin, &zmax, vert+i*4);
						FOUND();
					}
				}
				break;
			case GL_TRIANGLES:
				if (i%3==2) {
					if (select_triangle_in_viewscreen(vert2+(i-2)*4, vert2+(i-1)*4, vert2+i*4)) {
						ZMinMax(&zmin, &zmax, vert+(i-2)*4);
						ZMinMax(&zmin, &zmax, vert+(i-1)*4);
						ZMinMax(&zmin, &zmax, vert+i*4);
						FOUND();
					}
				}
				break;
			case GL_TRIANGLE_STRIP:
				if (i>1) {
					if (select_triangle_in_viewscreen(vert2+(i-2)*4, vert2+(i-1)*4, vert2+i*4)) {
						ZMinMax(&zmin, &zmax, vert+(i-2)*4);
						ZMinMax(&zmin, &zmax, vert+(i-1)*4);
						ZMinMax(&zmin, &zmax, vert+i*4);
						FOUND();
					}
				}
				break;
			case GL_TRIANGLE_FAN:
				if (i>1) {
					if (select_triangle_in_viewscreen(vert2, vert2+(i-1)*4, vert2+i*4)) {
						ZMinMax(&zmin, &zmax, vert);
						ZMinMax(&zmin, &zmax, vert+(i-1)*4);
						ZMinMax(&zmin, &zmax, vert+i*4);
						FOUND();
					}
				}
				break;
			default:
				free(vert); return;		// Should never go there!
		}
	}
	free(vert);
	if(found) {
		if (zmin<glstate->selectbuf.zmin) 	glstate->selectbuf.zmin=zmin;
		if (zmax>glstate->selectbuf.zmax) 	glstate->selectbuf.zmax=zmax;
	}
	#undef FOUND
}

void select_glDrawElements(const vertexattrib_t* vtx, GLenum mode, GLuint count, GLenum type, GLvoid * indices) {
	if (count == 0) return;
	if (vtx->pointer == NULL) return;

	GLushort *sind = (GLushort*)((type==GL_UNSIGNED_SHORT)?indices:NULL);
	GLuint *iind = (GLuint*)((type==GL_UNSIGNED_INT)?indices:NULL);

	GLsizei min, max;
	if(sind)
		getminmax_indices_us(sind, &max, &min, count);
	else
		getminmax_indices_ui(iind, &max, &min, count);
    max++;
	GLfloat *vert = copy_gl_array(vtx->pointer, vtx->type, 
			vtx->size, vtx->stride,
			GL_FLOAT, 4, 0, max, NULL);
	// ★Seashore(Bug2 根因)：copy_gl_array 把 width 之外的分量补 0，而位置向量的 GL 语义是
	// size<4 时 w=1（见 copy_gl_array_texcoord 对 j==3 的处理）。w=0 会让 vector_matrix 的
	// 平移列 a3·m[12..14] 整项清零，select 变换退化成 P·R·v → 假命中/全拒。补回 w=1。
	if (vtx->size < 4)
		for (int i=0; i<max; i++) vert[i*4+3] = 1.0f;
	GLfloat zmin=1e10f, zmax=-10e6f;
	int found = 0;
	for (int i=min; i<max; i++) {
		select_transform(vert+i*4);
		ZMinMax(&glstate->selectbuf.zminoverall, &glstate->selectbuf.zmaxoverall, vert+i*4);
	}

	#define FOUND()	{ 				\
		found = 1;					\
		glstate->selectbuf.hit = 1; \
		}

	if(sind) {
		for (int i=0; i<count; i++) {
			switch (mode) {
				case GL_POINTS:
					if (select_point_in_viewscreen(vert+sind[i]*4)) {
						ZMinMax(&zmin, &zmax, vert+sind[i]*4);
						FOUND();
					}
					break;
				case GL_LINES:
					if (i%2==1) {
						if (select_segment_in_viewscreen(vert+sind[(i-1)]*4, vert+sind[i]*4)) {
							ZMinMax(&zmin, &zmax, vert+sind[i-1]*4);
							ZMinMax(&zmin, &zmax, vert+sind[i]*4);
							FOUND();
						}
					}
					break;
				case GL_LINE_STRIP:
				case GL_LINE_LOOP:		//FIXME: the last "loop" segment is missing here
					if (i>0) {
						if (select_segment_in_viewscreen(vert+sind[(i-1)]*4, vert+sind[i]*4)) {
							ZMinMax(&zmin, &zmax, vert+sind[i-1]*4);
							ZMinMax(&zmin, &zmax, vert+sind[i]*4);
							FOUND();
						}
					}
					break;
				case GL_TRIANGLES:
					if (i%3==2) {
						if (select_triangle_in_viewscreen(vert+sind[(i-2)]*4, vert+sind[(i-1)]*4, vert+sind[i]*4)) {
							ZMinMax(&zmin, &zmax, vert+sind[i-2]*4);
							ZMinMax(&zmin, &zmax, vert+sind[i-1]*4);
							ZMinMax(&zmin, &zmax, vert+sind[i]*4);
							FOUND();
						}
					}
					break;
				case GL_TRIANGLE_STRIP:
					if (i>1) {
						if (select_triangle_in_viewscreen(vert+sind[(i-2)]*4, vert+sind[(i-1)]*4, vert+sind[i]*4)) {
							ZMinMax(&zmin, &zmax, vert+sind[i-2]*4);
							ZMinMax(&zmin, &zmax, vert+sind[i-1]*4);
							ZMinMax(&zmin, &zmax, vert+sind[i]*4);
							FOUND();
						}
					}
					break;
				case GL_TRIANGLE_FAN:
					if (i>1) {
						if (select_triangle_in_viewscreen(vert+sind[0]*4, vert+sind[(i-1)]*4, vert+sind[i]*4)) {
							ZMinMax(&zmin, &zmax, vert+sind[0]*4);
							ZMinMax(&zmin, &zmax, vert+sind[i-1]*4);
							ZMinMax(&zmin, &zmax, vert+sind[i]*4);
							FOUND();
						}	
					}
					break;
				default:
					free(vert); return;		// Should never go there!
			}
		} 
	} else {
		for (int i=0; i<count; i++) {
			switch (mode) {
				case GL_POINTS:
					if (select_point_in_viewscreen(vert+iind[i]*4)) {
						ZMinMax(&zmin, &zmax, vert+iind[i]*4);
						FOUND();
					}
					break;
				case GL_LINES:
					if (i%2==1) {
						if (select_segment_in_viewscreen(vert+iind[(i-1)]*4, vert+iind[i]*4)) {
							ZMinMax(&zmin, &zmax, vert+iind[i-1]*4);
							ZMinMax(&zmin, &zmax, vert+iind[i]*4);
							FOUND();
						}
					}
					break;
				case GL_LINE_STRIP:
				case GL_LINE_LOOP:		//FIXME: the last "loop" segment is missing here
					if (i>0) {
						if (select_segment_in_viewscreen(vert+iind[(i-1)]*4, vert+iind[i]*4)) {
							ZMinMax(&zmin, &zmax, vert+iind[i-1]*4);
							ZMinMax(&zmin, &zmax, vert+iind[i]*4);
							FOUND();
						}
					}
					break;
				case GL_TRIANGLES:
					if (i%3==2) {
						if (select_triangle_in_viewscreen(vert+iind[(i-2)]*4, vert+iind[(i-1)]*4, vert+iind[i]*4)) {
							ZMinMax(&zmin, &zmax, vert+iind[i-2]*4);
							ZMinMax(&zmin, &zmax, vert+iind[i-1]*4);
							ZMinMax(&zmin, &zmax, vert+iind[i]*4);
							FOUND();
						}
					}
					break;
				case GL_TRIANGLE_STRIP:
					if (i>1) {
						if (select_triangle_in_viewscreen(vert+iind[(i-2)]*4, vert+iind[(i-1)]*4, vert+iind[i]*4)) {
							ZMinMax(&zmin, &zmax, vert+iind[i-2]*4);
							ZMinMax(&zmin, &zmax, vert+iind[i-1]*4);
							ZMinMax(&zmin, &zmax, vert+iind[i]*4);
							FOUND();
						}
					}
					break;
				case GL_TRIANGLE_FAN:
					if (i>1) {
						if (select_triangle_in_viewscreen(vert+iind[0]*4, vert+iind[(i-1)]*4, vert+iind[i]*4)) {
							ZMinMax(&zmin, &zmax, vert+iind[0]*4);
							ZMinMax(&zmin, &zmax, vert+iind[i-1]*4);
							ZMinMax(&zmin, &zmax, vert+iind[i]*4);
							FOUND();
						}
					}
					break;
				default:
					free(vert); return;		// Should never go there!
			}
		}
	}
	free(vert);
	if(found) {
		if (zmin<glstate->selectbuf.zmin) 	glstate->selectbuf.zmin=zmin;
		if (zmax>glstate->selectbuf.zmax) 	glstate->selectbuf.zmax=zmax;
	}

	#undef FOUND
}

//Direct wrapper
AliasExport(GLint,glRenderMode,,(GLenum mode));
AliasExport_V(void,glInitNames);
AliasExport_V(void,glPopName);
AliasExport(void,glPushName,,(GLuint name));
AliasExport(void,glLoadName,,(GLuint name));
AliasExport(void,glSelectBuffer,,(GLsizei size, GLuint *buffer));
