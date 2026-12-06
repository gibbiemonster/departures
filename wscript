# Copyright (c) 2026 gibbiemonster
#
# Licensed under the Apache License, Version 2.0 (the "License");
# you may not use this file except in compliance with the License.
# You may obtain a copy of the License at
#
#     http://www.apache.org/licenses/LICENSE-2.0
#
# Unless required by applicable law or agreed to in writing, software
# distributed under the License is distributed on an "AS IS" BASIS,
# WITHOUT WARRANTIES OR CONDITIONS OF ANY KIND, either express or implied.
# See the License for the specific language governing permissions and
# limitations under the License.

import json
import os.path

top = '.'
out = 'build'

PROTOCOL = 'src/common/protocol.json'
PROTOCOL_HEADER = 'include/protocol.auto.h'


def run_webpack(ctx):
    # Bundles src/pkjs -> build/pebble-js-app.js and src/plugin -> plugin.js. The SDK checks
    # that the plugin script exists while configuring, so this has to run before that.
    root = ctx.path.abspath()
    webpack = os.path.join(root, 'node_modules', '.bin', 'webpack')
    if not os.path.exists(webpack):
        ctx.fatal('webpack is not installed. Run `npm install` first.')
    if ctx.exec_command([webpack, '--config', os.path.join(root, 'webpack.config.js')], cwd=root) != 0:
        ctx.fatal('webpack failed')


def options(ctx):
    ctx.load('pebble_sdk')


def configure(ctx):
    run_webpack(ctx)
    ctx.load('pebble_sdk')


def protocol_defines(protocol):
    defines = []
    for name, value in protocol.items():
        if isinstance(value, bool) or isinstance(value, str):
            continue
        if isinstance(value, int):
            defines.append((name, value))
        elif isinstance(value, list):
            defines.extend(('{}_{}'.format(name, item), i) for i, item in enumerate(value))
            defines.append(('{}_COUNT'.format(name), len(value)))
        elif isinstance(value, dict):
            for key, field in value.items():
                if isinstance(field, dict):
                    defines.append(('{}_{}_SHIFT'.format(name, key), field['shift']))
                    defines.append(('{}_{}_MASK'.format(name, key), (1 << field['bits']) - 1))
                else:
                    defines.append(('{}_{}'.format(name, key), field))
    return defines


def write_protocol_header(ctx):
    with open(ctx.path.find_node(PROTOCOL).abspath()) as f:
        protocol = json.load(f)
    lines = ['#pragma once', '', '// Generated from {} by wscript. Edit that file instead.'.format(PROTOCOL), '']
    lines += ['#define {} {}'.format(name, value) for name, value in protocol_defines(protocol)]
    text = '\n'.join(lines) + '\n'
    header = ctx.path.get_bld().make_node(PROTOCOL_HEADER)
    header.parent.mkdir()
    if not os.path.exists(header.abspath()) or header.read() != text:
        header.write(text)


def build(ctx):
    run_webpack(ctx)
    ctx.load('pebble_sdk')
    write_protocol_header(ctx)

    binaries = []
    cached_env = ctx.env
    for platform in ctx.env.TARGET_PLATFORMS:
        ctx.env = ctx.all_envs[platform]
        ctx.set_group(ctx.env.PLATFORM_NAME)
        app_elf = '{}/pebble-app.elf'.format(ctx.env.BUILD_DIR)
        ctx.pbl_build(source=ctx.path.ant_glob('src/c/**/*.c'), target=app_elf, bin_type='app')
        binaries.append({'platform': platform, 'app_elf': app_elf})
    ctx.env = cached_env

    # enableMultiJS is off, so the SDK packs this as is instead of running its own webpack.
    ctx.set_group('bundle')
    ctx.pbl_bundle(binaries=binaries,
                   js=[ctx.path.find_or_declare('pebble-js-app.js')])
