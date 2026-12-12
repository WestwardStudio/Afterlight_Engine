#!/usr/bin/env python3
# Copyright (c) 2026 Westward Studio. All Rights Reserved.
"""Offscreen GLES regression for the editor's *actual* Android host-depth fragment shader."""

import ctypes as c
import os
from pathlib import Path
import re
import unittest
from unittest.mock import patch

from compile_shaders import rewrite_for_dialect

VIEWPORT = Path(__file__).resolve().parents[1] / "App/Internal/editor/viewports"
BUILTINS = Path(__file__).resolve().parents[1] / "Runtime/RHI/Shader/built_in"
PTR, INT, UINT, FLOAT, STRING = c.c_void_p, c.c_int, c.c_uint, c.c_float, c.c_char_p


def function(lib, name, result, *args):
    fn = getattr(lib, name)
    fn.restype, fn.argtypes = result, args
    return fn


def ints(*values):
    return (INT * len(values))(*values)


class ViewportDepthGlesTest(unittest.TestCase):
    def setUp(self):
        try:
            egl, self.gl = c.CDLL("libEGL.so.1"), c.CDLL("libGLESv2.so.2")
        except OSError as exc:
            self.skipTest(f"EGL and GLES are required: {exc}")
        # Use a surfaceless EGL display on a headless host; the framebuffer itself is a pbuffer.
        with patch.dict(os.environ, EGL_PLATFORM=os.environ.get("EGL_PLATFORM", "surfaceless")):
            display = function(egl, "eglGetDisplay", PTR, PTR)(None)
            if not display or not function(egl, "eglInitialize", UINT, PTR, PTR, PTR)(display, None, None):
                self.skipTest("No usable EGL display")
        self.addCleanup(function(egl, "eglTerminate", UINT, PTR), display)
        self.assertTrue(function(egl, "eglBindAPI", UINT, UINT)(0x30A0))  # EGL_OPENGL_ES_API
        config, count = PTR(), INT()
        # PBUFFER_BIT, OPENGL_ES3_BIT, and exactly or at least 8 bits/channel including alpha.
        attrs = ints(0x3033, 1, 0x3040, 0x40, 0x3024, 8, 0x3023, 8, 0x3022, 8, 0x3021, 8, 0x3038)
        self.assertTrue(function(egl, "eglChooseConfig", UINT, PTR, PTR, PTR, INT, PTR)(
            display, attrs, c.byref(config), 1, c.byref(count)))
        if not count.value:
            self.skipTest("No RGBA8 GLES3 pbuffer configuration")
        surface = function(egl, "eglCreatePbufferSurface", PTR, PTR, PTR, PTR)(
            display, config, ints(0x3057, 1, 0x3056, 1, 0x3038))
        self.assertTrue(surface)
        self.addCleanup(function(egl, "eglDestroySurface", UINT, PTR, PTR), display, surface)
        context = function(egl, "eglCreateContext", PTR, PTR, PTR, PTR, PTR)(
            display, config, None, ints(0x3098, 3, 0x3038))
        self.assertTrue(context)
        self.addCleanup(function(egl, "eglDestroyContext", UINT, PTR, PTR), display, context)
        make_current = function(egl, "eglMakeCurrent", UINT, PTR, PTR, PTR, PTR)
        self.assertTrue(make_current(display, surface, surface, context))
        self.addCleanup(make_current, display, None, None, None)

    def compile_program(self, vertex, fragment):
        gl = self.gl
        program = gl.glCreateProgram()
        for kind, source in ((0x8B31, vertex), (0x8B30, fragment)):
            shader = gl.glCreateShader(kind)
            data = STRING(source.encode())
            gl.glShaderSource(shader, 1, c.byref(data), None)
            gl.glCompileShader(shader)
            ok, log = INT(), c.create_string_buffer(4096)
            gl.glGetShaderiv(shader, 0x8B81, c.byref(ok))
            gl.glGetShaderInfoLog(shader, len(log), None, log)
            self.assertTrue(ok.value, log.value)
            gl.glAttachShader(program, shader)
            gl.glDeleteShader(shader)
        gl.glLinkProgram(program)
        gl.glGetProgramiv(program, 0x8B82, c.byref(ok))
        gl.glGetProgramInfoLog(program, len(log), None, log)
        self.assertTrue(ok.value, log.value)
        return program

    def test_tone_mapping_keeps_vfx_coverage_without_opaque_depth(self):
        gl = self.gl
        source = (BUILTINS / "fullscreen_quad.glsl").read_text(encoding="utf-8")
        vao = UINT()
        gl.glGenVertexArrays(1, c.byref(vao))
        self.addCleanup(gl.glDeleteVertexArrays, 1, c.byref(vao))
        gl.glBindVertexArray(vao)
        textures = (UINT * 2)()
        gl.glGenTextures(2, textures)
        self.addCleanup(gl.glDeleteTextures, 2, textures)
        gl.glViewport(0, 0, 1, 1)
        gl.glDisable(0x0BD0)  # GL_DITHER

        def upload(unit, rgba):
            gl.glActiveTexture(0x84C0 + unit)
            gl.glBindTexture(0x0DE1, textures[unit])
            for parameter in (0x2800, 0x2801):
                gl.glTexParameteri(0x0DE1, parameter, 0x2600)  # GL_NEAREST
            data = (c.c_ubyte * 4)(*rgba)
            gl.glTexImage2D(0x0DE1, 0, 0x8058, 1, 1, 0, 0x1908, 0x1401, data)

        for profile in ("AE_COMPATIBILITY", "AE_MOBILE_PROFILE", ""):
            for lean in (False, True):
                with self.subTest(profile=profile or "Forward+", lean=lean):
                    defs = {"AE_MOBILE": 1, **({profile: 1} if profile else {}),
                            **({"AE_TM_LEAN": 1} if lean else {})}
                    program = self.compile_program(rewrite_for_dialect(source, "vert", "gles3", defs),
                                                   rewrite_for_dialect(source, "frag", "gles3", defs))
                    gl.glUseProgram(program)
                    uniform = lambda name: gl.glGetUniformLocation(program, name.encode())
                    gl.glUniform1i(uniform("uSourceTexture"), 0)
                    gl.glUniform1i(uniform("uSceneDepthTexture"), 1)
                    gl.glUniform1i(uniform("uWriteCoverageAlpha"), 1)

                    def alpha(vfx, coverage, depth):
                        upload(0, (245, 12, 190, coverage))
                        upload(1, (depth, 0, 0, 255))
                        gl.glUniform1i(uniform("uUseVfxCoverageAlpha"), vfx)
                        gl.glDrawArrays(4, 0, 3)
                        pixels = (c.c_ubyte * 4)()
                        gl.glReadPixels(0, 0, 1, 1, 0x1908, 0x1401, pixels)
                        self.assertEqual(gl.glGetError(), 0)
                        return pixels[3]

                    self.assertEqual(alpha(0, 128, 255), 0)  # No accidental background coverage.
                    self.assertEqual(alpha(1, 0, 255), 0)    # Empty viewport still transparent.
                    self.assertAlmostEqual(alpha(1, 128, 255), 128, delta=1)
                    self.assertEqual(alpha(1, 0, 128), 255)  # Opaque mesh still fully covered.
                    gl.glDeleteProgram(program)

    def test_distant_geometry_remains_distinct_from_neighbors_and_clear(self):
        gl = self.gl
        header = "#version 300 es\nprecision highp float;\nprecision highp int;\n"

        def editor_shader(path, name):
            match = re.search(rf'{name} = R"\(#version 330 core\n(.*?)\n\)"',
                              (VIEWPORT / path).read_text(encoding="utf-8"), re.S)
            self.assertIsNotNone(match, name)
            return header + match[1]

        # The ES implementation is the first kHostDepthFragmentShader definition.
        program = self.compile_program(editor_shader("viewport_surface.h", "kFullscreenTriangleVertexShader"),
                                       editor_shader("viewport_scene_interaction.cpp", "kHostDepthFragmentShader"))
        gl.glUseProgram(program)
        uniform = lambda name: gl.glGetUniformLocation(program, name.encode())
        gl.glUniform1i(uniform("uDepth"), 0)
        gl.glUniform2f(uniform("uOutSize"), FLOAT(1), FLOAT(1))
        gl.glUniform3f(uniform("uEye"), FLOAT(0), FLOAT(0), FLOAT(0))
        gl.glUniform3f(uniform("uForward"), FLOAT(0), FLOAT(0), FLOAT(1))
        # Orthographic inverse projection scaling NDC z into world units.
        inv = (FLOAT * 16)(*(1600 if i == 10 else int(i % 5 == 0) for i in range(16)))
        gl.glUniformMatrix4fv(uniform("uInvViewProj"), 1, 0, inv)
        texture = UINT()
        gl.glGenTextures(1, c.byref(texture))
        gl.glBindTexture(0x0DE1, texture)
        for parameter in (0x2800, 0x2801):
            gl.glTexParameteri(0x0DE1, parameter, 0x2600)  # GL_NEAREST
        gl.glDisable(0x0BD0)  # GL_DITHER: compare the packed data bytes, not display colors.
        gl.glViewport(0, 0, 1, 1)
        for z in (0.5, 0.99, 0.999, 0.9998, 0.99995, 0.99999, 1.0):
            with self.subTest(depth=z):
                sample = FLOAT(z)
                # GL_DEPTH_COMPONENT32F / GL_DEPTH_COMPONENT / GL_FLOAT
                gl.glTexImage2D(0x0DE1, 0, 0x8CAC, 1, 1, 0, 0x1902, 0x1406, c.byref(sample))
                gl.glDrawArrays(4, 0, 3)
                rgba = (c.c_ubyte * 4)()
                gl.glReadPixels(0, 0, 1, 1, 0x1908, 0x1401, rgba)
                self.assertEqual(gl.glGetError(), 0)
                distance = max(0, (2 * sample.value - 1) * 1600)
                expected = round(distance * 16777215 / 10000) if z != 1 else 0
                self.assertEqual(rgba[3], 255 if z != 1 else 0)
                self.assertLessEqual(abs(int.from_bytes(bytes(rgba[:3]), "big") - expected), 1)


if __name__ == "__main__":
    unittest.main()
