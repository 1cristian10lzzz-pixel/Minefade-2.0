#include "RmlUiRuntime.h"
#include "../blocks/BlockAtlasManifest.h"
#include <RmlUi/Core/Elements/ElementFormControlInput.h>

#include <android/log.h>

#include <algorithm>
#include <array>
#include <chrono>
#include <cctype>
#include <cmath>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <limits>
#include <new>
#include <string>
#include <vector>

namespace minefade {
namespace {
constexpr const char* kTag = "MinefadeRmlUi";
const auto kStartTime = std::chrono::steady_clock::now();
std::string gLastRmlLogMessage;

// RmlUi uses GLES state directly. Isolate that state once per UI frame so
// blend/scissor/viewport/texture/VAO changes cannot leak into the world pass.
class ScopedRmlUiGlState {
public:
    ScopedRmlUiGlState() {
        glGetIntegerv(GL_CURRENT_PROGRAM, &program_);
        glGetIntegerv(GL_VERTEX_ARRAY_BINDING, &vertexArray_);
        glGetIntegerv(GL_ARRAY_BUFFER_BINDING, &arrayBuffer_);
        glGetIntegerv(GL_VIEWPORT, viewport_.data());
        glGetIntegerv(GL_SCISSOR_BOX, scissorBox_.data());
        glGetIntegerv(GL_ACTIVE_TEXTURE, &activeTexture_);
        glActiveTexture(GL_TEXTURE0);
        glGetIntegerv(GL_TEXTURE_BINDING_2D, &textureUnit0_);
        glActiveTexture(static_cast<GLenum>(activeTexture_));

        glGetIntegerv(GL_BLEND_SRC_RGB, &blendSrcRgb_);
        glGetIntegerv(GL_BLEND_DST_RGB, &blendDstRgb_);
        glGetIntegerv(GL_BLEND_SRC_ALPHA, &blendSrcAlpha_);
        glGetIntegerv(GL_BLEND_DST_ALPHA, &blendDstAlpha_);
        glGetIntegerv(GL_BLEND_EQUATION_RGB, &blendEquationRgb_);
        glGetIntegerv(GL_BLEND_EQUATION_ALPHA, &blendEquationAlpha_);
        glGetIntegerv(GL_DEPTH_FUNC, &depthFunc_);
        glGetBooleanv(GL_DEPTH_WRITEMASK, &depthWriteMask_);
        glGetBooleanv(GL_COLOR_WRITEMASK, colorWriteMask_.data());

        blendEnabled_ = glIsEnabled(GL_BLEND);
        depthEnabled_ = glIsEnabled(GL_DEPTH_TEST);
        cullEnabled_ = glIsEnabled(GL_CULL_FACE);
        scissorEnabled_ = glIsEnabled(GL_SCISSOR_TEST);
    }

    ~ScopedRmlUiGlState() {

        glUseProgram(static_cast<GLuint>(program_));
        glBindVertexArray(static_cast<GLuint>(vertexArray_));
        glBindBuffer(GL_ARRAY_BUFFER, static_cast<GLuint>(arrayBuffer_));
        glActiveTexture(GL_TEXTURE0);
        glBindTexture(GL_TEXTURE_2D, static_cast<GLuint>(textureUnit0_));
        glActiveTexture(static_cast<GLenum>(activeTexture_));

        glViewport(viewport_[0], viewport_[1], viewport_[2], viewport_[3]);
        glScissor(scissorBox_[0], scissorBox_[1], scissorBox_[2], scissorBox_[3]);
        glBlendFuncSeparate(static_cast<GLenum>(blendSrcRgb_),
                            static_cast<GLenum>(blendDstRgb_),
                            static_cast<GLenum>(blendSrcAlpha_),
                            static_cast<GLenum>(blendDstAlpha_));
        glBlendEquationSeparate(static_cast<GLenum>(blendEquationRgb_),
                                static_cast<GLenum>(blendEquationAlpha_));
        glDepthFunc(static_cast<GLenum>(depthFunc_));
        glDepthMask(depthWriteMask_);
        glColorMask(colorWriteMask_[0], colorWriteMask_[1],
                    colorWriteMask_[2], colorWriteMask_[3]);
        SetEnabled(GL_BLEND, blendEnabled_);
        SetEnabled(GL_DEPTH_TEST, depthEnabled_);
        SetEnabled(GL_CULL_FACE, cullEnabled_);
        SetEnabled(GL_SCISSOR_TEST, scissorEnabled_);
    }

    ScopedRmlUiGlState(const ScopedRmlUiGlState&) = delete;
    ScopedRmlUiGlState& operator=(const ScopedRmlUiGlState&) = delete;

private:
    static void SetEnabled(GLenum capability, GLboolean enabled) {
        if (enabled == GL_TRUE) glEnable(capability);
        else glDisable(capability);
    }

    GLint program_{0};
    GLint vertexArray_{0};
    GLint arrayBuffer_{0};
    GLint activeTexture_{GL_TEXTURE0};
    GLint textureUnit0_{0};
    GLint blendSrcRgb_{GL_ONE};
    GLint blendDstRgb_{GL_ZERO};
    GLint blendSrcAlpha_{GL_ONE};
    GLint blendDstAlpha_{GL_ZERO};
    GLint blendEquationRgb_{GL_FUNC_ADD};
    GLint blendEquationAlpha_{GL_FUNC_ADD};
    GLint depthFunc_{GL_LESS};
    std::array<GLint, 4> viewport_{0, 0, 1, 1};
    std::array<GLint, 4> scissorBox_{0, 0, 1, 1};
    std::array<GLboolean, 4> colorWriteMask_{GL_TRUE, GL_TRUE, GL_TRUE, GL_TRUE};
    GLboolean depthWriteMask_{GL_TRUE};
    GLboolean blendEnabled_{GL_FALSE};
    GLboolean depthEnabled_{GL_FALSE};
    GLboolean cullEnabled_{GL_FALSE};
    GLboolean scissorEnabled_{GL_FALSE};
};

constexpr char kHudDocument[] = R"RML(
<rml>
<head>
<title>Minefade HUD</title>
<style>
body { margin: 0; padding: 0; width: 100%; height: 100%; overflow: hidden; font-family: Roboto; color: #f3f6f8; }
#topbar { position: absolute; z-index: 8; top: 8dp; left: 8dp; right: 8dp; height: 40dp; display: flex; align-items: center; justify-content: flex-end; pointer-events: none; }
#topbar button { pointer-events: auto; }
#brand { display: none; }
#stats { color: #f3f8fb; font-size: 9dp; background: #1c344acb; padding: 7dp 10dp; border: 1dp #d7e8ef66; border-radius: 10dp; text-shadow: none; }
#minimap { position: absolute; z-index: 9; top: 54dp; left: 10dp; width: 98dp; padding: 5dp; display: flex; flex-direction: column; opacity: 1; visibility: visible; background: #10243aee; border: 1dp #d7e8efcc; border-radius: 8dp; box-shadow: none; }
#minimap-grid { width: 88dp; height: 88dp; display: flex; flex-direction: row; flex-wrap: wrap; gap: 1dp; border: 1dp #e2f0f4aa; border-radius: 5dp; overflow: hidden; background: #173047; }
#minimap-north { position: absolute; right: 4dp; top: 3dp; width: 15dp; height: 15dp; text-align: center; color: #ffffff; font-size: 9dp; background: #142638cc; border-radius: 8dp; }
.map-tile { width: 11dp; height: 11dp; border-radius: 1dp; }
.map-low { background: #6c8064; }
.map-mid { background: #52805b; }
.map-high { background: #8b9185; }
.map-water { background: #326f9a; }
.map-player { background: #d9ed94; border: 1dp #f8ffe8; border-radius: 5dp; }
.map-sand { background: #c6a35c; }
.map-snow { background: #d7e8ee; }
.map-rock { background: #737c83; }
.map-wet { background: #657d69; }
.map-unknown { background: #1d2d3b; }
#minimap-title { color: #dcebf5; font-size: 8dp; font-weight: bold; text-align: center; margin-bottom: 3dp; }
#minimap-coords { margin-top: 3dp; text-align: center; color: #d4e4e9; font-size: 8dp; }
.actions { display: flex; flex-direction: row; align-items: center; gap: 6dp; }
button { color: #f7fbff; background: #142638bb; border: 1dp #d7e8ef66; border-radius: 9dp; padding: 6dp 9dp; font-size: 11dp; }
button, .slot, #minimap, .panel, #chat-message { transition: background-color 0.14s linear, border-color 0.14s linear, opacity 0.18s linear; }
.slot { transition: background-color 0.14s linear, border-color 0.14s linear; }
#target-progress-fill { transition: width 0.10s linear; }
#pickup { transition: opacity 0.16s linear; }
button:hover { background: #365a77; }
button:active { background: #47789b; }
#crosshair { display: block; position: absolute; z-index: 5; left: 50%; top: 50%; width: 16dp; height: 16dp; margin-left: -8dp; margin-top: -8dp; pointer-events: none; }
#crosshair-v { position: absolute; left: 7dp; top: 0dp; width: 2dp; height: 16dp; background: #ffffffee; border: 1dp #152331aa; }
#crosshair-h { position: absolute; left: 0dp; top: 7dp; width: 16dp; height: 2dp; background: #ffffffee; border: 1dp #152331aa; }
#crosshair-center { position: absolute; left: 6dp; top: 6dp; width: 4dp; height: 4dp; border-radius: 2dp; background: #e7f6ad; }
#hint { display: none; }
.panel { position: absolute; left: 50%; top: 50%; width: 310dp; margin-left: -155dp; margin-top: -112dp; padding: 16dp; background: #101d2bf5; border: 1dp #8ca9bd99; border-radius: 16dp; display: none; }
.panel h1 { font-size: 20dp; margin: 0dp 0dp 10dp 0dp; color: #ffffff; }
.panel p { font-size: 12dp; color: #c8d3db; margin: 3dp 0dp 12dp 0dp; }
.panel .actions { flex-wrap: wrap; }
#quickbar { position: absolute; z-index: 7; bottom: 10dp; left: 50%; margin-left: 0dp; display: flex; flex-direction: row; gap: 2.5dp; padding: 0dp; background: transparent; border: 0dp transparent; border-radius: 0dp; box-shadow: none; }
.slot { position: relative; width: 34dp; min-width: 34dp; height: 36dp; text-align: center; padding: 0dp; display: flex; align-items: center; justify-content: center; background: #30363dcc; border: 1dp #7e878fbb; border-radius: 2dp; color: #ffffff; font-size: 9dp; }
.slot:active { background: #59636b; }
.slot img { width: 26dp; height: 26dp; display: block; margin: auto; }
.slot .slot-count { position: absolute; right: 1dp; bottom: 0dp; color: #ffffff; font-size: 8dp; text-shadow: 0dp 1dp 2dp #000000; }
.slot-durability { position: absolute; left: 3dp; right: 3dp; bottom: 2dp; height: 3dp; background: #000000aa; border-radius: 2dp; overflow: hidden; }
.slot-durability span { display: block; height: 3dp; background: #9ad27d; }
.inventory-row { position: relative; flex-wrap: wrap; }
.inventory-row.inventory-cursor { border: 2dp #d9e9a4; background: #627d4f; }
.inventory-hint { color: #d3e1eb; font-size: 8dp; padding: 4dp 2dp; }
.inventory-durability { display: block; flex-basis: 100%; height: 3dp; margin-left: 26dp; margin-top: -2dp; background: #000000aa; border-radius: 2dp; overflow: hidden; }
.inventory-durability span { display: block; height: 3dp; background: #9ad27d; }
.selected-durability { font-size: 8dp; color: #c9e3ad; margin-left: 5dp; }
.inventory-row { display: flex; align-items: center; gap: 7dp; color: #e0e8ed; font-size: 12dp; padding: 5dp 2dp; border-bottom: 1dp #43576a; }
.inventory-icon { width: 19dp; height: 19dp; }
#inventory, #pause, #perspective, #chat { width: 38dp; min-width: 38dp; height: 38dp; padding: 0dp; text-align: center; background: #142638cc; border: 1dp #d8e6ee77; border-radius: 11dp; }
#movement-pad { position: absolute; z-index: 6; left: 14dp; bottom: 54dp; width: 132dp; height: 132dp; border-radius: 18dp; background: transparent; border: none; pointer-events: none; }
.pad-arrow { position: absolute; width: 42dp; height: 42dp; display: flex; align-items: center; justify-content: center; text-align: center; color: #f5fbff; font-size: 21dp; font-weight: bold; text-shadow: 0dp 1dp 2dp #071321; border: 1dp #d7e8ef88; border-radius: 11dp; background: #1b3850dd; pointer-events: none; }
#move-up { left: 45dp; top: 2dp; }
#move-down { left: 45dp; bottom: 2dp; }
#move-left { left: 2dp; top: 45dp; }
#move-right { right: 2dp; top: 45dp; }
#jump { position: absolute; z-index: 7; right: 22dp; bottom: 60dp; width: 56dp; height: 56dp; padding: 2dp; text-align: center; border-radius: 18dp; background: #2f6479f2; border: 2dp #d9e9a4ee; color: #ffffff; font-size: 20dp; }
#attack { position: absolute; z-index: 7; right: 24dp; bottom: 126dp; width: 50dp; height: 50dp; padding: 1dp; text-align: center; border-radius: 16dp; background: #7d3d36ee; border: 2dp #f0c1a1cc; color: #fff7f0; font-size: 17dp; }
#movement-pad #crouch { position: absolute; z-index: 8; left: 45dp; top: 45dp; right: auto; bottom: auto; width: 42dp; height: 42dp; padding: 0dp; text-align: center; border-radius: 11dp; background: #20394cf0; border: 1dp #c3d8e8aa; color: #f5fbff; font-size: 15dp; pointer-events: auto; }
#inventory-panel { z-index: 9; left: 50%; top: 50%; width: 94%; height: 88%; margin-left: -47%; margin-top: -44%; padding: 7dp; background: #20344aef; border: 2dp #a9c1d4aa; border-radius: 13dp; overflow: hidden; }
.inventory-layout { width: 100%; height: 100%; display: flex; flex-direction: row; gap: 8dp; }
.inventory-left, .inventory-right { width: 50%; height: 100%; overflow-y: auto; background: #263449ee; border: 1dp #a8bdce66; border-radius: 9dp; padding: 7dp; }
.inventory-left { min-width:0dp; display:flex; flex-direction:column; }
.inventory-right { display: flex; flex-direction: column; }
.inventory-heading { font-size: 12dp; color: #f2f7fb; padding: 3dp 4dp 7dp 4dp; border-bottom: 1dp #d9e9f044; }
.inventory-equipment { display: flex; flex-direction: row; flex-wrap: wrap; gap: 4dp; padding: 5dp 0dp; }
.equipment-slot { width: 43dp; height: 36dp; background: #33465e; border: 1dp #c4d6e255; border-radius: 5dp; text-align: center; padding: 5dp 1dp; font-size: 8dp; color: #dbe8f0; }
.inventory-grid { display: flex; flex-direction: row; flex-wrap: wrap; gap: 3dp; padding-top: 5dp; }
.inventory-row { width: 48dp; height: 48dp; display: flex; flex-direction: column; align-items: center; justify-content: center; gap: 2dp; background: #3a5067; border: 1dp #d4e2ed88; border-radius: 6dp; color: #f1f6fa; font-size: 8dp; padding: 3dp; }
.inventory-icon { width: 23dp; height: 23dp; }
.material-row { display: flex; flex-direction: row; align-items: center; gap: 7dp; color: #e3edf4; font-size: 10dp; padding: 5dp 3dp; border-bottom: 1dp #aabed044; }
.material-row .inventory-icon { width: 20dp; height: 20dp; }
.inventory-row span { max-width: 42dp; overflow: hidden; }
.inventory-actions { display: flex; flex-direction: row; justify-content: flex-end; gap: 5dp; padding-top: 5dp; }
#crafting-panel { z-index: 10; left: 50%; top: 50%; width: 94%; height: 88%; margin-left: -47%; margin-top: -44%; padding: 9dp; background: #20344af5; border: 2dp #a9c1d4aa; border-radius: 13dp; overflow: hidden; }
#crafting-panel .recipe-title { font-size: 13dp; color: #f2f7fb; margin-bottom: 6dp; }
#crafting-recipes { height: 90%; overflow-y: auto; display: flex; flex-direction: row; flex-wrap: wrap; align-content: flex-start; gap: 5dp; }
#crafting-panel button { width: 48%; min-height: 42dp; background: #36516b; border: 1dp #a8c1d4aa; border-radius: 7dp; font-size: 10dp; padding: 5dp; }
.recipe-category { width: 100%; color: #d8f0a4; font-size: 11dp; padding: 5dp 2dp 2dp 2dp; border-bottom: 1dp #d8f0a455; }
#pause-panel { z-index: 10; width: 270dp; margin-left: -135dp; }
#pause-panel { z-index: 10; width: 270dp; margin-left: -135dp; }
#mod-ui-panel { z-index: 13; width: 92%; max-width: 420dp; max-height: 82%; margin-left: -46%; overflow-y: auto; }
#mod-ui-list { display: flex; flex-direction: column; gap: 5dp; max-height: 60%; overflow-y: auto; }
#mod-ui-list button { width: 100%; min-height: 38dp; text-align: left; }
#mod-ui-panel .mod-ui-title { color: #f0f6fa; font-size: 14dp; margin-bottom: 8dp; }
#mod-ui-panel .mod-ui-empty { color: #f0e4d2; font-size: 10dp; padding: 8dp; }
#pause-panel .actions { justify-content: center; gap: 6dp; flex-wrap: wrap; }
#pause-settings-panel { z-index: 12; width: 280dp; margin-left: -140dp; }
#pause-settings-panel .actions { justify-content: center; margin-top: 6dp; }
#crafting-filters { flex-wrap: wrap; justify-content: flex-start; gap: 3dp; padding: 3dp 0dp; }
#crafting-filters button { width: auto; min-width: 44dp; min-height: 30dp; font-size: 7dp; padding: 3dp 5dp; }
#craft-search { background: #385c78; border-color: #a7c3d9; font-weight: bold; }
#crafting-recipes { height: 68%; }
#pause-panel button { min-width: 104dp; }
.panel h1, .panel p { display: none; }
#target { position: absolute; z-index: 4; left: 50%; top: 57%; margin-left: -75dp; min-width: 150dp; text-align: center; color: #ffffff; font-size: 11dp; text-shadow: 0dp 1dp 3dp #000000; display: none; pointer-events: none; }
#target-progress { width: 100dp; height: 4dp; margin: 5dp auto 0dp auto; background: #ffffff33; border-radius: 4dp; overflow: hidden; }
#target-progress-fill { height: 4dp; width: 0%; background: #b9f27c; border-radius: 4dp; }
#selected-item { position: absolute; z-index: 6; left: 50%; bottom: 59dp; margin-left: -95dp; width: 190dp; max-width: 82%; padding: 4dp 8dp; display: none; flex-direction: row; align-items: center; justify-content: center; gap: 6dp; color: #ffffff; font-size: 10dp; text-shadow: 0dp 1dp 3dp #000000; background: #171c22d9; border: 1dp #aeb8c255; border-radius: 4dp; pointer-events: none; }
#selected-item img { width: 32dp; height: 32dp; }
#pickup { position: absolute; z-index: 5; right: 12dp; bottom: 54dp; color: #ffffff; font-size: 11dp; text-shadow: 0dp 1dp 3dp #000000; background: #102131bb; border: 1dp #d9e9a455; border-radius: 9dp; padding: 6dp 9dp; pointer-events: none; }

#inventory-panel { z-index: 9; }
#starter-chest-panel { z-index: 11; width: 92%; max-width: 520dp; max-height: 82%; margin-left: -46%; padding: 10dp; background: #17293cf5; border: 2dp #8ca8c5; border-radius: 10dp; overflow-y: auto; }
#starter-chest-panel .container-title { color: #e7f1fa; font-size: 13dp; padding: 2dp 4dp 8dp 4dp; border-bottom: 1dp #7694b455; }
#starter-chest-panel #starter-chest-items { display: flex; flex-direction: row; flex-wrap: wrap; align-content: flex-start; gap: 4dp; padding: 8dp 0dp; }
#starter-chest-panel .container-slot { width: 10.6%; min-width: 30dp; height: 44dp; padding: 2dp; background: #20384f; border: 1dp #7290a9; border-radius: 3dp; }
#starter-chest-panel .container-slot img { width: 24dp; height: 24dp; }
#starter-chest-panel .container-slot span { font-size: 7dp; color: #e9f1f6; }
#starter-chest-panel .container-empty { color: #7890a2; }
#starter-chest-panel .actions { justify-content: center; flex-wrap: wrap; gap: 6dp; }
#starter-chest-panel button { min-width: 84dp; min-height: 34dp; }
#death-panel { z-index: 20; width: 286dp; margin-left: -143dp; margin-top: -104dp; padding: 18dp; background: #251a25f5; border: 2dp #d46c70dd; border-radius: 14dp; }
.death-title { color: #ff7e83; text-align: center; font-size: 23dp; font-weight: bold; margin-bottom: 8dp; }
.death-subtitle { color: #e4d8dc; text-align: center; font-size: 11dp; margin-bottom: 16dp; }
#death-panel .actions { justify-content: center; gap: 8dp; }
#death-panel button { min-width: 110dp; }
#chat-message { position: absolute; z-index: 12; left: 50%; bottom: 62dp; width: 78%; margin-left: -39%; padding: 7dp 10dp; border-radius: 10dp; border: 1dp #d9e9a466; background: #101d2be8; color: #f3f7f8; font-size: 10dp; text-align: center; display: none; pointer-events: none; }

#vitals { position: absolute; z-index: 6; left: 50%; bottom: 72dp; margin-left: -42%; width: 84%; min-height: 24dp; padding: 0dp; display: flex; flex-direction: row; align-items: center; justify-content: center; gap: 7dp; background: transparent; border: 0dp transparent; border-radius: 0dp; box-shadow: none; }
#vitals { position: absolute; z-index: 6; left: 50%; bottom: 72dp; margin-left: -42%; width: 84%; min-height: 24dp; padding: 0dp; display: flex; flex-direction: row; align-items: center; justify-content: center; gap: 7dp; background: transparent; border: 0dp transparent; border-radius: 0dp; box-shadow: none; }
.vital-bar { display: flex; flex-direction: row; align-items: center; gap: 3dp; width: 76dp; }
.vital-symbol { width: 10dp; text-align: center; font-size: 10dp; }
.vital-track { width: 62dp; height: 8dp; background: #0b1420; border: 1dp #8ba0b2aa; border-radius: 3dp; overflow: hidden; }
.vital-fill { width: 100%; height: 8dp; border-radius: 2dp; transition: width 0.12s linear; }
#vitals { position: absolute; z-index: 6; left: 50%; bottom: 72dp; width: 84%; margin-left: -42%; display: flex; flex-direction: row; align-items: center; justify-content: center; gap: 7dp; padding: 0dp; background: transparent; border: 0dp transparent; box-shadow: none; }
#vitals-health-fill { background: #ff5e63; }
#vitals-hunger-fill { background: #e5a34e; }
.vital-group { display: flex; flex-direction: row; align-items: center; gap: 1dp; white-space: nowrap; font-size: 10dp; }
.heart-on { color: #ff5e63; } .heart-off { color: #713e4a; }
.food-on { color: #f5a45b; } .food-off { color: #75533c; }
.armor-on { color: #e3f2ff; } .armor-off { color: #566a7b; }
#vitals-level { color: #d5f38c; font-size: 10dp; min-width: 25dp; text-align: right; font-weight: bold; }
#vitals-xp { width: 62dp; height: 5dp; background: #243240; border: 1dp #8296a5aa; border-radius: 4dp; overflow: hidden; }
#vitals-xp-fill { width: 0%; height: 5dp; background: #9fdf59; border-radius: 4dp; }
#quickbar { bottom: 12dp; gap: 3dp; padding: 0dp; background: transparent; border: 0dp transparent; border-radius: 0dp; box-shadow: none; }
.slot { height: 42dp; background: #101923e8; border: 1dp #98a8b7bb; border-radius: 3dp; font-size: 11dp; }
.slot img { width: 31dp; height: 31dp; }
.slot .slot-count { right: 2dp; bottom: 0dp; font-size: 10dp; text-shadow: 0dp 1dp 2dp #000000; }
#selected-item { bottom: 108dp; min-height: 30dp; padding: 5dp 10dp; background: #101a27ed; border: 1dp #d4e3eeaa; border-radius: 6dp; font-size: 11dp; }
#inventory-panel { z-index: 9; width: 96%; height: 91%; margin-left: -48%; margin-top: -45.5%; padding: 7dp; background: #111f31f8; border: 2dp #d5e1ee; border-radius: 9dp; overflow: hidden; }
.inventory-layout { width: 100%; height: 100%; display: flex; flex-direction: row; gap: 6dp; }
.inventory-left { width: 30%; min-width: 88dp; height: 100%; display: flex; flex-direction: column; gap: 5dp; background: #192b40; border: 1dp #69839a; border-radius: 6dp; padding: 6dp; overflow-y: auto; }
.inventory-right { width: 68%; height: 100%; display: flex; flex-direction: column; gap: 5dp; background: #192b40; border: 1dp #69839a; border-radius: 6dp; padding: 6dp; overflow-y: auto; }
.inventory-heading { color: #e9f1f7; font-size: 10dp; font-weight: bold; padding: 4dp 3dp; border-bottom: 1dp #d2dfeb66; }
.inventory-hint { color: #aebfd0; font-size: 7dp; padding: 2dp; }
.inventory-equipment { display: flex; flex-direction: row; flex-wrap: wrap; gap: 4dp; align-content: flex-start; }
.equipment-slot { width: 46%; height: 43dp; background: #233c55; border: 1dp #b0c4d7; border-radius: 4dp; font-size: 7dp; color: #ebf7ff; padding: 2dp; }
.equipment-slot img { width: 28dp; height: 28dp; }
.inventory-grid { display: flex; flex-direction: row; flex-wrap: wrap; align-content: flex-start; gap: 3dp; padding-top: 4dp; overflow-y: auto; }
.inventory-row { width: 36dp; height: 42dp; display: flex; flex-direction: column; align-items: center; justify-content: center; background: #213a54; border: 1dp #829db6; border-radius: 4dp; font-size: 7dp; padding: 2dp; }
.inventory-row.inventory-cursor { border: 2dp #f1d17c; background: #3b536d; }
.inventory-icon { width: 23dp; height: 23dp; }
.inventory-row span { max-width: 100%; font-size: 6dp; color: #eaf1f7; overflow: hidden; }
.inventory-durability { width: 23dp; height: 3dp; background: #071321; border-radius: 2dp; overflow: hidden; }
.inventory-durability span { display: block; height: 3dp; background: #9ad27d; }
.material-row { display: flex; flex-direction: row; align-items: center; gap: 5dp; min-height: 25dp; font-size: 8dp; color: #e2ebf2; }
.material-row .inventory-icon { width: 20dp; height: 20dp; }
#crafting-panel { z-index: 10; width: 96%; height: 91%; margin-left: -48%; margin-top: -45.5%; padding: 8dp; background: #111f31f8; border: 2dp #d5e1ee; border-radius: 9dp; overflow: hidden; }
#crafting-panel .recipe-title { color: #e9f1f7; font-size: 12dp; padding: 4dp 3dp 7dp 3dp; border-bottom: 1dp #d2dfeb66; }
.crafting-workbench { width: 100%; min-height: 58dp; display: flex; flex-direction: column; justify-content: center; background: #1b3047; border: 1dp #8099b2; border-radius: 5dp; padding: 6dp; margin-bottom: 6dp; }
.workbench-title { color: #dceaf5; font-size: 10dp; font-weight: bold; }
.crafting-note { color: #aebfd0; font-size: 8dp; margin-top: 4dp; }
#crafting-recipes { height: 76%; overflow-y: auto; display: flex; flex-direction: row; flex-wrap: wrap; align-content: flex-start; gap: 4dp; }
#crafting-panel button { width: 48%; min-height: 40dp; background: #203b56; border: 1dp #91a9c1; border-radius: 4dp; font-size: 8dp; padding: 4dp; }
#crafting-panel .inventory-actions button { width: auto; min-width: 104dp; }
.craft-recipe-icon { width: 24dp; height: 24dp; margin-right: 5dp; }
.recipe-category { width: 100%; color: #d8f0a4; font-size: 9dp; padding: 4dp 2dp; border-bottom: 1dp #d8f0a455; }


/* Minefade 1.9 warm-slate HUD refresh. Keep all gameplay nodes and callbacks intact. */
body { color: #f5eee4; }
#topbar #stats, button, #inventory, #pause, #perspective, #chat {
  color: #fff4e3; background: #302923dd; border-color: #b69a75aa;
}
button:hover { background: #574332; }
button:active { background: #765332; }
#minimap { background: #211d1aee; border-color: #c1a77fbb; }
#minimap-grid { background: #342b22; border-color: #c1a77f88; }
#minimap-north { background: #392c20dd; color: #fff1d8; }
#minimap-title, #minimap-coords { color: #e9d8bd; }
#quickbar {
  left: 88dp; right: 8dp; bottom: 12dp; margin-left: 0dp;
  justify-content: stretch; gap: 2dp; padding: 0dp;
  background: transparent; border: 0dp transparent; box-shadow: none;
}
#quickbar .slot {
  flex: 1; width: auto; min-width: 0dp; height: 42dp;
  background: #292522e8; border: 1dp #b69a75bb; border-radius: 5dp;
  color: #fff3df;
}
#quickbar .slot img { width: 25dp; height: 25dp; }
#quickbar .slot:active { background: #5b422c; }
#quickbar .slot.inventory-cursor, #quickbar .slot:focus {
  border: 2dp #ffc66e; background: #493522;
}
#vitals {
  position: absolute; z-index: 7; left: 8dp; right: auto; bottom: 12dp;
  width: 72dp; min-height: 0dp; margin-left: 0dp; padding: 0dp;
  display: flex; flex-direction: column; align-items: stretch;
  justify-content: flex-end; gap: 4dp;
  background: transparent; border: 0dp transparent; border-radius: 0dp;
  box-shadow: none;
}
#vitals .vital-bar { width: 72dp; gap: 3dp; }
#vitals .vital-symbol { width: 10dp; color: #ffc36a; }
#vitals .vital-track {
  width: 58dp; height: 8dp; background: #171412cc;
  border: 1dp #b69a75aa; border-radius: 3dp;
}
#vitals-health-fill { background: #ff5e63; }
#vitals-hunger-fill { background: #c98536; }
#vitals-armor { display: flex; flex-direction: row; justify-content: center; gap: 2dp; }
#vitals-level { width: 72dp; min-width: 72dp; color: #ffd18a; text-align: center; }
#vitals-xp {
  width: 72dp; height: 6dp; background: #211b16;
  border: 1dp #b69a75aa; border-radius: 4dp;
}
#vitals-xp-fill { height: 6dp; background: #ffc05c; }
#inventory-panel, #crafting-panel {
  background: #211d1af7; border-color: #c4a77d;
}
.inventory-left, .inventory-right { background: #2b241f; border-color: #826b50; }
.inventory-heading, #crafting-panel .recipe-title { color: #fff0d8; border-color: #b69a7555; }
.inventory-hint, .crafting-note { color: #d0bda4; }
.equipment-slot, .inventory-row { background: #403126; border-color: #a98a64; color: #fff1dc; }
.inventory-row.inventory-cursor { background: #5a4028; border-color: #ffc66e; }
#crafting-panel button { background: #493522; border-color: #b99a70; color: #fff1dc; }
.recipe-category { color: #ffc66e; border-color: #ffc66e66; }
.crafting-workbench { background: #34271e; border-color: #a98a64; }
#selected-item, #pickup, #chat-message {
  background: #211b17e8; border-color: #c5a777aa; color: #fff1dc;
}
#quickbar, #vitals { box-shadow: none; }

/* Minefade 2.4.3 · warm sandstone interface system.
   Replaces near-black/navy panels with readable stone, parchment and amber surfaces.
   Existing IDs, DOM structure and gameplay callbacks are intentionally preserved. */
body { color: #34291f; }
#topbar #stats {
  color: #fff4df; background: #5a4633e8; border: 1dp #e4c28b;
  border-radius: 8dp; padding: 6dp 9dp; text-shadow: none;
}
/* Removed legacy light minimap theme; the compact map uses the opaque dark theme below. */
button, #inventory, #pause, #perspective, #chat {
  color: #fff4e3; background: #765638; border: 1dp #c9a36f;
  border-radius: 8dp; text-shadow: none;
}
button:hover { background: #8a6844; }
button:active { background: #a77b48; }
.panel {
  background: #e8d8bd; border: 2dp #a9875b; border-radius: 12dp;
  box-shadow: none; color: #382b20;
}
.panel h1 { color: #493523; }
.panel p { color: #6c5843; }
#inventory-panel, #crafting-panel, #starter-chest-panel,
#pause-panel, #pause-settings-panel, #death-panel, #mod-ui-panel {
  background: #e8d8bd; border: 2dp #a9875b; border-radius: 12dp;
}
#mod-ui-panel .mod-ui-title { color: #493523; }
#mod-ui-panel .mod-ui-empty { color: #715b43; }
#mod-ui-panel button { background: #795a39; border-color: #c9a36f; color: #fff5e4; }
.inventory-left, .inventory-right {
  background: #d9c5a5; border: 1dp #b49368; border-radius: 8dp;
}
.inventory-heading, #crafting-panel .recipe-title {
  color: #493523; border-color: #b49368;
}
.inventory-hint, .crafting-note { color: #715b43; }
.equipment-slot, .inventory-row {
  background: #cbb28d; border: 1dp #9f8057; color: #3e2e20;
}
.inventory-row.inventory-cursor { background: #f0d29a; border: 2dp #a66d27; }
.inventory-durability, .slot-durability { background: #a18a6c; }
#crafting-panel button, #starter-chest-panel button {
  background: #795a39; border-color: #c9a36f; color: #fff5e4;
}
.crafting-workbench { background: #d1b995; border-color: #a9875b; }
.recipe-category { color: #8a5a20; border-color: #bd965e; }
#starter-chest-panel .container-title { color: #493523; border-color: #b49368; }
#starter-chest-panel .container-slot { background: #d3bd99; border-color: #a9875b; }
#starter-chest-panel .container-slot span { color: #493523; }
#death-panel { background: #ead0c2; border-color: #b76b55; }
#death-panel h1 { color: #713b2d; }
#selected-item, #pickup, #chat-message {
  color: #fff4df; background: #6a5036eF; border: 1dp #d6b27e;
  border-radius: 7dp; text-shadow: none;
}
#vitals .vital-track { background: #d4c1a2; border: 1dp #9f8057; }
#vitals-xp { background: #d4c1a2; border-color: #9f8057; }
#quickbar .slot {
  background: #e4d2b4cc; border: 1dp #a9875b; color: #493523;
  border-radius: 5dp;
}
#quickbar .slot.inventory-cursor, #quickbar .slot:focus {
  background: #f4d79c; border: 2dp #b7782c;
}
#vitals { background: transparent; border: 0dp transparent; box-shadow: none; }
#quickbar { background: transparent; border: 0dp transparent; box-shadow: none; }
#movement-pad .pad-arrow {
  color: #fff4e3; background: #795a39dd; border: 1dp #d6b27e;
  text-shadow: none;
}
#jump { background: #a8783d; border-color: #f2d59a; color: #fff8e9; }
#attack { background: #a45e48; border-color: #e6b59a; color: #fff4e8; }
#movement-pad #crouch { background: #795a39; border-color: #d6b27e; color: #fff4e3; }



/* Pixel-art inventory and crafting panels: crisp corners and clear slot states. */
#inventory-panel, #crafting-panel {
  background: #d8c29d; border: 3dp #6f5032; border-radius: 0dp;
  padding: 8dp; box-shadow: none;
}
.inventory-left, .inventory-right {
  background: #b99a70; border: 2dp #765638; border-radius: 0dp;
}
.inventory-row, .equipment-slot {
  background: #dfc69d; border: 2dp #80603c; border-radius: 0dp;
  color: #382719;
}
.inventory-row.inventory-cursor { background: #f6d58f; border: 2dp #9d5c20; }
#crafting-panel button {
  background: #795a39; border: 2dp #c9a36f; border-radius: 0dp; color: #fff4e3;
}
#quickbar .slot { border-radius: 0dp; }
#quickbar .slot-count { font-weight: bold; }

/* Expanded map: same live terrain sample as the minimap, with readable tile scale. */
#world-map-panel {
  position: absolute; z-index: 30; left: 4%; top: 6%;
  width: 92%; height: 88%; margin-left: 0dp; margin-top: 0dp;
  padding: 12dp; display: none; flex-direction: column; align-items: center;
  background: #e8d8bd; border: 2dp #a9875b; border-radius: 14dp;
}
#world-map-title { color: #493523; font-size: 16dp; font-weight: bold; margin-bottom: 8dp; }
#world-map-grid {
  width: 195dp; height: 195dp; display: flex; flex-direction: row;
  flex-wrap: wrap; align-content: flex-start; gap: 1dp; overflow: hidden;
  background: #c4b08e; border: 1dp #92744f; border-radius: 7dp;
}
#world-map-grid .map-tile { width: 13dp; height: 13dp; }
#world-map-grid .map-player { border: 2dp #fff4c4; }
#world-map-coords { color: #4b3827; font-size: 10dp; margin: 8dp 0dp; }
#world-map-close { min-width: 110dp; }

#world-map-panel { position: absolute; z-index: 30; left: 4%; top: 6%; width: 92%; height: 88%; margin-left: 0dp; margin-top: 0dp; padding: 12dp; display: none; flex-direction: column; align-items: center; background: #e8d8bd; border: 2dp #a9875b; border-radius: 14dp; }
#world-map-title { color: #493523; font-size: 16dp; font-weight: bold; margin-bottom: 8dp; }
#world-map-grid { width: 195dp; height: 195dp; display: flex; flex-direction: row; flex-wrap: wrap; align-content: flex-start; gap: 1dp; overflow: hidden; background: #c4b08e; border: 1dp #92744f; border-radius: 7dp; }
#world-map-grid .map-tile { width: 13dp; height: 13dp; }
#world-map-coords { color: #4b3827; font-size: 10dp; margin: 8dp 0dp; }

/* Pause menu redesign: Minecraft Java-inspired layout, keeping the existing action IDs. */
#pause-panel {
  position: absolute; left: 0dp; top: 0dp; width: 100%; height: 100%;
  margin: 0dp; padding: 0dp; border: 0dp transparent; border-radius: 0dp;
  background: transparent; overflow: hidden; z-index: 30;
}
#pause-panel .pause-dim {
  position: absolute; left: 0dp; top: 0dp; width: 100%; height: 100%;
  background: rgba(5, 9, 15, 0.76);
}
#pause-panel .pause-shell {
  position: absolute; left: 50%; top: 7%; bottom: 7%; width: 92%;
  max-width: 560dp; margin-left: -46%; padding: 15dp;
  background: #202b38f5; border: 2dp #9aabb8; border-radius: 10dp;
  overflow-y: auto;
  /* RmlUi mobile flex sizing: explicitly stretch content so long labels do not
     collapse the heading into a narrow intrinsic-width column on landscape. */
  display: flex; flex-direction: column; align-items: stretch; width: 92%; max-width: 560dp; box-sizing: border-box;
}
#pause-panel .pause-heading {
  display: block; width: 100%; min-width: 0dp; flex: 0 0 auto; align-self: stretch; box-sizing: border-box;
}
#pause-panel .pause-columns {
  display: flex; flex-direction: column; align-items: stretch;
  width: 100%; min-width: 0dp; box-sizing: border-box;
}
#pause-panel .pause-main-actions,
#pause-panel .pause-side {
  display: flex; flex-direction: column; align-items: stretch;
  width: 100%; min-width: 0dp; box-sizing: border-box;
}
#pause-panel .pause-main-actions button {
  display: flex; width: 100%; min-width: 0dp; box-sizing: border-box;
  flex-shrink: 0; white-space: normal;
}
#pause-panel .pause-heading > div,
#pause-panel .pause-side > div {
  width: 100%; min-width: 0dp; box-sizing: border-box;
}
#pause-panel .pause-heading {
  padding: 4dp 5dp 13dp 5dp; border-bottom: 2dp #718596;
}
#pause-panel .pause-kicker {
  color: #c3d4df; font-size: 8dp; letter-spacing: 1dp; font-weight: bold;
}
#pause-panel .pause-title {
  color: #ffffff; font-size: 23dp; font-weight: bold; margin-top: 4dp;
  text-shadow: 0dp 2dp 2dp #000000;
}
#pause-panel .pause-subtitle {
  color: #c5d1da; font-size: 10dp; margin-top: 4dp;
}
#pause-panel .pause-columns {
  display: flex; flex-direction: column; gap: 10dp; padding-top: 12dp;
}
#pause-panel .pause-main-actions {
  width: 100%; display: flex; flex-direction: column; gap: 8dp;
}
#pause-panel .pause-main-actions button {
  width: 100%; min-height: 54dp; margin: 0dp; padding: 8dp 12dp;
  display: flex; flex-direction: column; align-items: flex-start;
  justify-content: center; text-align: left;
  background: #34495b; border: 2dp #879aaa; border-radius: 5dp;
  color: #ffffff;
}
#pause-panel .pause-main-actions button:hover {
  background: #536a7e; border-color: #d5e0e7;
}
#pause-panel .pause-main-actions button:active {
  background: #71879a;
}
#pause-panel .pause-main-actions .pause-primary {
  background: #456b48; border-color: #a7c5a0;
}
#pause-panel .pause-main-actions .pause-exit {
  background: #65433d; border-color: #c69a8e;
}
#pause-panel .pause-button-title {
  color: #ffffff; font-size: 12dp; font-weight: bold;
}
#pause-panel .pause-button-note {
  color: #d3dce3; font-size: 8dp; margin-top: 2dp;
}
#pause-panel .pause-side {
  width: 100%; display: flex; flex-direction: column; gap: 8dp;
}
#pause-panel .pause-side-title {
  color: #d5e2eb; font-size: 9dp; font-weight: bold;
  padding: 3dp 2dp; border-bottom: 1dp #718596;
}
#pause-panel .pause-info-card {
  background: #172330; border: 1dp #526778; border-radius: 4dp;
  padding: 8dp;
}
#pause-panel .pause-info-label {
  color: #9fb5c5; font-size: 7dp; font-weight: bold;
}
#pause-panel .pause-info-value {
  color: #f0f5f8; font-size: 10dp; font-weight: bold; margin-top: 4dp;
}
#pause-panel .pause-info-note {
  color: #b8c6d0; font-size: 8dp; margin-top: 3dp;
}
#pause-panel .pause-footer {
  color: #93a7b6; font-size: 7dp; margin-top: auto; padding-top: 8dp;
}


/* Minefade 1.x mobile inventory rebuild: 9 fixed columns, readable slots, warm pixel-art panels. */
#inventory-panel, #crafting-panel {
  left: 2%; top: 3%; width: 96%; height: 94%; flex-direction: column;
  margin-left: 0dp; margin-top: 0dp; padding: 7dp;
  background: #e4d2b3; border: 3dp #735334; border-radius: 0dp;
  color: #392918; overflow: hidden; box-shadow: none;
}
.inventory-header, .crafting-header {
  width: 100%; height: 38dp; display: flex; flex-direction: row;
  align-items: center; justify-content: space-between;
  background: #b88d5a; border: 2dp #755033; padding: 3dp 5dp;
  margin-bottom: 5dp;
}
.inventory-title, .crafting-title {
  color: #fff2d8; font-size: 13dp; font-weight: bold;
}
.inventory-header button, .crafting-header button {
  min-width: 66dp; height: 28dp; padding: 2dp 6dp;
  background: #735033; border: 2dp #d8b47a; border-radius: 0dp;
  color: #fff2d8; font-size: 9dp;
}
.inventory-layout {
  width: 100%; height: auto; flex: 1; min-height: 0dp;
  display: flex; flex-direction: column; gap: 5dp; overflow: hidden;
}
.inventory-left {
  width: 100%; height: 76dp; min-width: 0dp; flex: 0 0 auto;
  display: flex; flex-direction: row; align-items: center; gap: 5dp;
  padding: 4dp; overflow: hidden;
  background: #cdb18a; border: 2dp #8b6842; border-radius: 0dp;
}
.inventory-left .inventory-heading {
  width: auto; min-width: 36dp; border: 0dp; padding: 2dp;
  color: #4c351f; font-size: 8dp; font-weight: bold;
}
.inventory-equipment {
  flex: 1; display: flex; flex-direction: row; flex-wrap: nowrap;
  align-items: center; justify-content: flex-start; gap: 4dp; padding: 0dp;
}
.equipment-slot {
  width: 48dp; min-width: 42dp; height: 48dp; padding: 2dp;
  display: flex; flex-direction: column; align-items: center; justify-content: center;
  background: #e8d5b3; border: 2dp #8a6842; border-radius: 0dp;
  color: #50371f; font-size: 7dp;
}
.equipment-slot img { width: 28dp; height: 28dp; }
.inventory-left .inventory-actions { width: auto; padding: 0dp; }
.inventory-left .inventory-actions button {
  min-width: 44dp; min-height: 34dp; padding: 2dp 5dp;
  background: #8a6239; border: 2dp #d8b47a; border-radius: 0dp;
  color: #fff4df; font-size: 8dp;
}
.inventory-right {
  width: 100%; height: auto; min-height: 0dp; flex: 1;
  display: flex; flex-direction: column; gap: 4dp; padding: 5dp;
  overflow: hidden; background: #d6bd98; border: 2dp #8b6842; border-radius: 0dp;
}
.inventory-right .inventory-heading {
  color: #4b341e; font-size: 9dp; font-weight: bold;
  padding: 2dp 3dp; border-bottom: 2dp #a47b4d;
}
.inventory-hint { color: #71583b; font-size: 7dp; padding: 1dp 2dp; }
.inventory-grid {
  width: 100%; flex: 1; min-height: 0dp; display: flex;
  flex-direction: row; flex-wrap: wrap; align-content: flex-start;
  justify-content: space-between; gap: 2dp; padding: 2dp; overflow: hidden;
}
.inventory-row {
  position: relative; width: 9.7%; min-width: 0dp; height: 36dp;
  flex: 0 0 9.7%; display: flex; flex-direction: row;
  align-items: center; justify-content: center; padding: 0dp;
  background: #ead9b9; border: 1dp #9a7952; border-radius: 0dp;
  color: #3e2c1c; font-size: 8dp;
}
 .inventory-row .inventory-icon { width: 22dp; height: 22dp; }
.inventory-row .inventory-item-name { display: none; }
.inventory-count {
  position: absolute; right: 1dp; bottom: 0dp; min-width: 9dp;
  text-align: right; color: #2f2115; font-size: 8dp;
  font-weight: bold; text-shadow: 1dp 1dp #f4e6c9;
}
.inventory-durability {
  position: absolute; left: 2dp; right: 2dp; bottom: 2dp;
  height: 3dp; background: #765d3e; border: 1dp #ead8b4;
}
.inventory-durability span { display: block; height: 2dp; background: #5b8b45; }
.inventory-row.inventory-cursor { background: #f7e3a6; border: 3dp #a35f20; }
.inventory-row:active { background: #f4d18a; }
.inventory-actions { display: flex; flex-direction: row; justify-content: flex-end; gap: 4dp; padding-top: 2dp; }
.inventory-right .inventory-actions button {
  min-width: 74dp; min-height: 30dp; padding: 2dp 6dp;
  background: #8a6239; border: 2dp #d8b47a; border-radius: 0dp;
  color: #fff4df; font-size: 8dp;
}
#inventory-catalog {
  display: flex; flex-direction: column; gap: 4dp; max-height: 190dp;
  overflow-y: auto; padding: 3dp; background: #d8c19d; border: 1dp #9a7952;
}
#inventory-materials-heading { display: none; }
.craft-recipe-tools { display:flex; flex-direction:column; gap:3dp; margin-left:3dp; }
.craft-favorite-star, .craft-transfer {
  min-width:22dp; min-height:20dp; display:flex; align-items:center; justify-content:center;
  background:#f1e2c4; border:1dp #9a7952; color:#6c4b22; font-size:12dp;
}
.craft-transfer { color:#416b38; }
#crafting-input-grid { display:flex; flex-direction:row; flex-wrap:wrap; gap:2dp; margin:4dp 0dp; }
.craft-input-slot { width:30dp; height:30dp; display:flex; align-items:center; justify-content:center;
  position:relative; background:#e9d8b8; border:1dp #9a7952; }
.craft-input-slot img { width:22dp; height:22dp; }
.craft-input-slot span { position:absolute; right:1dp; bottom:0dp; font-size:7dp; color:#392918; }
.craft-input-slot i { display:none; }
#crafting-panel { display: none; flex-direction: column; background: #e4d2b3; border: 3dp #735334; }
.crafting-searchbar {
  display: flex; flex-direction: row; align-items: center; gap: 5dp;
  min-height: 34dp; padding: 3dp 0dp;
}
.crafting-searchbar input {
  flex: 1; min-width: 80dp; height: 30dp; padding: 3dp 6dp;
  background: #f4e5c7; border: 2dp #9a7952; border-radius: 0dp;
  color: #3e2c1c; font-size: 9dp;
}
.crafting-searchbar button {
  min-height: 30dp; padding: 3dp 7dp; background: #8a6239;
  border: 2dp #c49b66; border-radius: 0dp; color: #fff4df; font-size: 8dp;
}
#craft-only-available.filter-active, #craft-favorites-only.filter-active {
  background: #557b45; border-color: #d5e7a5; color: #fffbe8;
}
#crafting-filters {
  flex-wrap: nowrap; justify-content: flex-start; gap: 3dp;
  overflow-x: auto; padding: 3dp 0dp;
}
#crafting-filters button {
  min-width: 48dp; min-height: 28dp; padding: 2dp 5dp;
  background: #c4a174; border: 2dp #8a6844; border-radius: 0dp;
  color: #432f1c; font-size: 7dp;
}
.crafting-hint { color: #6d5235; font-size: 8dp; padding: 2dp 3dp; }
#crafting-recipes {
  width: 100%; height: auto; flex: 1; min-height: 0dp;
  display: flex; flex-direction: row; flex-wrap: wrap;
  align-content: flex-start; justify-content: space-between;
  gap: 4dp; overflow-y: auto; padding: 3dp;
}
#crafting-panel .recipe-category {
  width: 100%; color: #72502d; font-size: 9dp; font-weight: bold;
  padding: 4dp 2dp; border-bottom: 2dp #b38a58;
}
#crafting-panel button.craft-recipe-card {
  width: 48.5%; min-height: 70dp; padding: 4dp;
  display: flex; flex-direction: row; align-items: center;
  background: #d6bd98; border: 2dp #9a7952; border-radius: 0dp;
  color: #3e2c1c; font-size: 8dp; text-align: left;
}
#crafting-panel button.craft-recipe-card.recipe-craftable {
  background: #d4e0b6; border-color: #5f874b; color: #304a27;
}
#crafting-panel button.craft-recipe-card.recipe-unavailable {
  background: #d7c5a9; border-color: #a17f58; color: #755d42;
}
.craft-recipe-output {
  width: 32dp; min-width: 32dp; height: 40dp; display: flex;
  flex-direction: column; align-items: center; justify-content: center;
  margin-right: 4dp; background: #f1e2c4; border: 1dp #9a7952;
}
.craft-recipe-icon { width: 25dp; height: 25dp; }
.craft-output-count { color: #49331d; font-size: 7dp; }
.craft-recipe-info { flex: 1; display: flex; flex-direction: column; gap: 2dp; }
.craft-recipe-name { color: inherit; font-size: 8dp; font-weight: bold; }
.craft-recipe-ingredients { display: flex; flex-direction: row; flex-wrap: wrap; gap: 2dp; }
.craft-ingredient {
  min-width: 25dp; display: flex; flex-direction: row;
  align-items: center; gap: 1dp; padding: 1dp;
  background: #f0e1c4; border: 1dp #b2946c;
}
.craft-ingredient img { width: 14dp; height: 14dp; }
.craft-ingredient-count { color: #49331d; font-size: 7dp; font-weight: bold; }
.craft-recipe-status { font-size: 7dp; color: inherit; }
#pause-panel, #pause-settings-panel, #death-panel, #mod-ui-panel, #starter-chest-panel {
  background: #e8d8bd; border: 3dp #8a6842; border-radius: 0dp;
  color: #392918; box-shadow: none;
}
#pause-panel button, #pause-settings-panel button, #death-panel button,
#mod-ui-panel button, #starter-chest-panel button {
  background: #8a6239; border: 2dp #c9a36f; border-radius: 0dp; color: #fff4df;
}
#chat-message, #selected-item, #pickup {
  background: #ead9b9; border: 2dp #9a7952; border-radius: 0dp;
  color: #392918; text-shadow: none;
}
#minimap { background: #211d1a; border: 1dp #c1a77f; border-radius: 8dp; }
#minimap-title, #minimap-coords { color: #e9d8bd; }
/* Keep the 36 inventory slots in four exact rows of nine at every landscape width. */
#inventory-items { gap: 2dp; align-content: flex-start; }
#inventory-items .inventory-row { width: 9.5%; min-width: 0dp; flex-shrink: 0; height: 42dp; padding: 1dp; }
#inventory-items .inventory-row .inventory-icon { width: 70%; height: 70%; }

/*
 * Minefade 1.x mobile HUD: compact controls, clear survival colours and a live minimap.
 * Kept as final overrides so all existing document IDs and native action bindings remain intact.
 */
#topbar { top: 6dp; height: 36dp; align-items: center; }
#topbar .actions { gap: 4dp; }
#topbar #stats {
  min-width: 52dp; padding: 5dp 8dp; border-radius: 8dp;
  font-size: 9dp; font-weight: bold; text-align: center;
  color: #fff7e9; background: #403126ee; border: 1dp #d3b17d;
}
#topbar button {
  min-width: 30dp; height: 30dp; padding: 0dp 2dp;
  border-radius: 8dp; font-size: 8dp; font-weight: bold;
  color: #fff6e6; background: #765638f0; border: 1dp #d7b27a;
}
#topbar #map-open { min-width: 36dp; }
#topbar #pause { min-width: 32dp; font-size: 10dp; font-weight: bold; }
#topbar #starter-chest-open { min-width: 42dp; font-size: 7dp; }

/* The 7x7 map remains tied to the live world sample, not a decorative texture. */
#minimap {
  top: 48dp; left: auto; right: 10dp; width: 92dp; padding: 5dp;
  background: #211d1aee; border: 1dp #c1a77fbb;
  border-radius: 8dp; box-shadow: 0dp 2dp 5dp #00000066;
}
#minimap-title {
  margin-bottom: 3dp; color: #f0dfc2; font-size: 8dp;
  font-weight: bold; letter-spacing: 1dp;
}
#minimap-grid {
  width: 80dp; height: 80dp; gap: 1dp;
  background: #342b22; border: 1dp #c1a77f88; border-radius: 5dp;
}
#minimap-grid .map-tile {
  width: 10dp; height: 10dp; min-width: 10dp;
  border-radius: 1dp;
}
#minimap-grid .map-player {
  border: 2dp #fff4b8; border-radius: 50%;
  background: #f1d65e;
}
#minimap-north {
  top: 3dp; right: 4dp; width: 16dp; height: 16dp;
  border: 1dp #c1a77f; background: #392c20dd;
  color: #fff1d8; font-size: 9dp; font-weight: bold;
  border-radius: 8dp;
}
#minimap-coords {
  margin-top: 3dp; color: #e9d8bd;
  font-size: 7dp; font-weight: bold;
}

/* Compact nine-slot bar: each slot has a fixed measured width, never flexes to fill the screen. */
#quickbar {
  left: auto; right: auto; bottom: 10dp;
  display: flex; flex-direction: row; flex-wrap: nowrap;
  justify-content: flex-start; align-items: center;
  gap: 3dp; padding: 4dp;
  background: #241d18bb; border: 1dp #b49469;
  border-radius: 7dp; box-shadow: 0dp 2dp 5dp #00000066;
}
#quickbar .slot {
  flex: 0 0 auto; min-width: 0dp; max-width: 30dp;
  height: 36dp; padding: 0dp;
  display: flex; align-items: center; justify-content: center;
  background: #30271feF; border: 1dp #a98b62;
  border-radius: 4dp; color: #fff2d8; font-size: 8dp;
}
#quickbar .slot img { width: 24dp; height: 24dp; }
#quickbar .slot .slot-count { right: 1dp; bottom: 0dp; font-size: 8dp; }
#quickbar .slot.inventory-cursor,
#quickbar .slot:focus {
  background: #65502c; border: 2dp #ffe08a;
}

/* Survival readout: heart-red health, amber hunger and green XP. */
#vitals {
  left: 8dp; right: auto; bottom: 10dp; width: 76dp;
  margin-left: 0dp; padding: 0dp; gap: 4dp;
  display: flex; flex-direction: column; align-items: stretch;
  justify-content: flex-end; background: transparent;
  border: 0dp transparent; box-shadow: none;
}
#vitals .vital-bar { width: 72dp; gap: 3dp; }
#vitals .vital-symbol { width: 12dp; font-size: 11dp; font-weight: bold; }
#vitals .heart-on, #vitals-health .vital-symbol { color: #e53935; }
#vitals .food-on, #vitals-hunger .vital-symbol { color: #e0b35c; }
#vitals .heart-off { color: #75434a; }
#vitals .food-off { color: #765b3b; }
#vitals .vital-track {
  width: 56dp; height: 8dp; background: #33261e;
  border: 1dp #9c805f; border-radius: 3dp;
}
#vitals .vital-fill { height: 8dp; border-radius: 2dp; }
#vitals-health-fill { background: #e53935; }
#vitals-hunger-fill { background: #e0b35c; }
#vitals-armor { display: flex; flex-direction: row; justify-content: center; gap: 2dp; }
#vitals-level { width: 72dp; color: #f0cf8c; text-align: center; font-size: 8dp; font-weight: bold; }
#vitals-xp {
  width: 72dp; height: 6dp; background: #33291e;
  border: 1dp #9c805f; border-radius: 4dp;
}
#vitals-xp-fill { width: 0%; height: 6dp; background: #43a047; border-radius: 4dp; }

/* Larger touch targets with simple font-safe labels for Android system fonts. */
#movement-pad { width: 132dp; height: 132dp; }
#movement-pad .pad-arrow {
  width: 42dp; height: 42dp; font-size: 16dp; font-weight: bold;
  color: #fff8ea; background: #765638eF; border: 1dp #ddbd8b;
  border-radius: 10dp; text-shadow: none;
}
#movement-pad #crouch {
  width: 42dp; height: 42dp; font-size: 12dp; font-weight: bold;
  color: #fff8ea; background: #5b4833; border: 1dp #ddbd8b;
}
#jump {
  width: 54dp; height: 54dp; font-size: 17dp; font-weight: bold;
  color: #fff8e9; background: #a8783d; border: 2dp #f0d39a;
  border-radius: 15dp;
}
#attack {
  width: 48dp; height: 48dp; font-size: 13dp; font-weight: bold;
  color: #fff4e8; background: #a45e48; border: 2dp #e6b59a;
}


/* Minefade phase 1: the minimap itself is the map button. */
#minimap {
  position: absolute; z-index: 12; top: 54dp; right: 10dp; left: auto;
  width: 98dp; min-width: 98dp; height: auto; padding: 4dp;
  display: flex; flex-direction: column; align-items: center; gap: 2dp;
  background: #10171d; border: 1dp #c5a477;
  border-radius: 8dp; box-shadow: 0dp 2dp 7dp #00000066;
  color: #f2e4ce; pointer-events: auto;
}
#minimap:active { background: #1e282ef5; }
#minimap-title { width: 100%; margin: 0dp; color: #f2e4ce; text-align: center; }
#minimap-grid {
  width: 64dp; height: 64dp; flex: none; display: block;
  padding: 0dp; overflow: hidden; background: #342b22;
  border: 1dp #c1a77f; border-radius: 3dp;
}
#minimap-image { width: 64dp; height: 64dp; display: block; }
#minimap-north { right: 3dp; top: 3dp; background: #342b22dd; color: #fff1d8; }
#minimap-coords { margin-top: 1dp; color: #ead9bd; font-size: 7dp; }
#world-map-panel {
  background: #10171df5; border: 1dp #c5a477;
  border-radius: 9dp; color: #f2e4ce;
}
#world-map-title, #world-map-coords { color: #f2e4ce; }
#world-map-facing { color: #f2e4ce; font-size: 17dp; margin-bottom: 5dp; }
#world-map-grid { background: transparent; border-color: #c5a47766; }


/* Final pause layout fallback: RmlUi flex intrinsic sizing was collapsing
   modal children to their minimum text width on Android landscape. Use normal
   block flow for the modal structure and keep flex only inside button labels. */
#pause-panel .pause-shell {
  display: block; width: 92%; max-width: 560dp; box-sizing: border-box;
}
#pause-panel .pause-heading,
#pause-panel .pause-heading > div,
#pause-panel .pause-columns,
#pause-panel .pause-main-actions,
#pause-panel .pause-side {
  display: block; width: 100%; min-width: 100%; box-sizing: border-box;
}
#pause-panel .pause-columns { padding-top: 12dp; }
#pause-panel .pause-main-actions button {
  display: block; width: 100%; min-width: 100%; box-sizing: border-box;
  margin: 0dp 0dp 8dp 0dp; text-align: left;
}
#pause-panel .pause-button-title,
#pause-panel .pause-button-note { display: block; width: 100%; }
#pause-panel .pause-side > div { width: 100%; min-width: 100%; }
</style>
</head>
<body>
<div id="topbar">
  <div class="actions">
    <div id="stats">FPS --</div>
    <button id="starter-chest-open" aria-label="Cofre inicial">▣</button>
    <button id="chat" aria-label="Chat">▱</button>
    <button id="inventory" aria-label="Inventario">▦</button>
    <button id="perspective" aria-label="Cambiar perspectiva">◉</button>
    <button id="pause" aria-label="Pausar">Ⅱ</button>
  </div>
</div>
<button id="minimap" type="button" aria-label="Abrir mapa"><div id="minimap-title">◎</div><div id="minimap-grid"><img id="minimap-image" src="minefade://minimap"/></div><div id="minimap-north">N</div><div id="minimap-coords">X 0 · Z 0</div></button><div id="world-map-panel"><div id="world-map-title">MAPA DEL MUNDO</div><div id="world-map-grid"></div><div id="world-map-coords">X 0 · Z 0</div><div id="world-map-facing">N</div><button id="world-map-close">Cerrar mapa</button></div>
<div id="crosshair"><div id="crosshair-v"></div><div id="crosshair-h"></div><div id="crosshair-center"></div></div>
<div id="movement-pad">
  <div id="move-up" class="pad-arrow">↑</div><div id="move-down" class="pad-arrow">↓</div>
  <div id="move-left" class="pad-arrow">←</div><div id="move-right" class="pad-arrow">→</div>
  <button id="crouch" aria-label="Agacharse">⌄</button>
</div>
<div id="hint"></div>
<div id="vitals"><div id="vitals-health" class="vital-bar"><span class="vital-symbol heart-on">♥</span><div class="vital-track"><div id="vitals-health-fill" class="vital-fill"></div></div></div><div id="vitals-hunger" class="vital-bar"><span class="vital-symbol food-on">◆</span><div class="vital-track"><div id="vitals-hunger-fill" class="vital-fill"></div></div></div><div class="vital-group" id="vitals-armor"></div><div id="vitals-level">NV 1</div><div id="vitals-xp"><div id="vitals-xp-fill"></div></div></div>
<div id="quickbar">
  <button class="slot" id="slot-0"></button><button class="slot" id="slot-1"></button><button class="slot" id="slot-2"></button>
  <button class="slot" id="slot-3"></button><button class="slot" id="slot-4"></button><button class="slot" id="slot-5"></button>
  <button class="slot" id="slot-6"></button><button class="slot" id="slot-7"></button><button class="slot" id="slot-8"></button>
</div>
<button id="jump" aria-label="Saltar">↑</button>
<div id="target"><div id="target-name"></div><div id="target-progress"><div id="target-progress-fill"></div></div></div>
<div id="selected-item"></div>
<div id="pickup"></div>
<div id="inventory-panel" class="panel">
  <div class="inventory-header">
    <div class="inventory-title">INVENTARIO</div>
    <button id="inventory-close">CERRAR</button>
  </div>
  <div class="inventory-layout" id="inventory-layout">
    <div class="inventory-left" id="inventory-left">
      <div class="inventory-heading">RECETAS · CATÁLOGO</div>
      <div id="inventory-catalog" class="inventory-catalog"></div>
      <div class="inventory-heading">EQUIPO</div>
      <div class="inventory-equipment" id="equipment-items"></div>
      <div class="inventory-actions"><button id="eat">Comer</button></div>
    </div>
    <div class="inventory-right" id="inventory-right">
      <div class="inventory-heading">MOCHILA · 36 ESPACIOS · 9 COLUMNAS</div>
      <div class="inventory-hint">Toca una casilla y después otra para mover o combinar.</div>
      <div id="inventory-items" class="inventory-grid"></div>
      <div class="inventory-actions"><button id="inventory-split">Dividir pila</button><button id="inventory-drop">Soltar 1</button></div>
    </div>
  </div>
</div>
<div id="crafting-panel" class="panel">
  <div class="crafting-header">
    <div class="crafting-title">MESA DE FABRICACIÓN</div>
    <button id="crafting-close">CERRAR</button>
  </div>
  <div class="crafting-searchbar">
    <input id="crafting-search" type="text" maxlength="48" placeholder="Buscar objeto o receta"/>
    <button id="craft-search">BUSCAR</button>
    <button id="craft-only-available">SOLO FABRICABLES</button>
    <button id="craft-favorites-only">FAVORITOS</button>
  </div>
  <div id="crafting-filters" class="inventory-actions">
    <button id="craft-filter-all">Todo</button><button id="craft-filter-basic">Básico</button>
    <button id="craft-filter-building">Construcción</button><button id="craft-filter-mechanisms">Mecanismos</button>
    <button id="craft-filter-minerals">Minerales</button><button id="craft-filter-tools">Equipo</button>
    <button id="craft-filter-mods">Mods</button>
  </div>
  <div class="crafting-hint">Toca una receta para fabricarla. Los ingredientes disponibles se muestran en verde.</div>
  <div class="crafting-workspace">
    <div id="crafting-recipes"></div>
    <aside class="crafting-side-info">
      <div class="crafting-side-title">TALLER</div>
      <div class="crafting-side-title">CUADRÍCULA 3×3</div><div id="crafting-input-grid"></div><div class="crafting-side-mark">✦</div>
      <div class="crafting-side-copy">Toca una receta de la lista para fabricarla. Si faltan materiales, vuelve al inventario y reúne los ingredientes necesarios.</div>
      <div class="crafting-side-tip">Las recetas disponibles se resaltan en verde. Las que necesitan materiales adicionales permanecen visibles.</div>
    </aside>
  </div>
</div>
<div id="pause-panel" class="panel">
  <div class="pause-dim"></div>
  <div id="pause-shell" class="pause-shell">
    <div id="pause-heading" class="pause-heading">
      <div class="pause-kicker">MINEFADE · MENÚ DEL JUEGO</div>
      <div class="pause-title">Partida en pausa</div>
      <div class="pause-subtitle">El mundo está detenido. ¿Qué quieres hacer?</div>
    </div>
    <div id="pause-columns" class="pause-columns">
      <div id="pause-main-actions" class="pause-main-actions">
        <button id="resume" class="pause-primary"><span class="pause-button-title">Volver al juego</span><span class="pause-button-note">Continuar tu aventura</span></button>
        <button id="pause-settings"><span class="pause-button-title">Ajustes</span><span class="pause-button-note">Gráficos y opciones rápidas</span></button>
        <button id="hud-layout-open"><span class="pause-button-title">Personalizar controles</span><span class="pause-button-note">Mueve y coloca los botones a tu gusto</span></button>
        <button id="mod-ui-open"><span class="pause-button-title">Interfaces de mods</span><span class="pause-button-note">Abrir paneles disponibles</span></button>
        <button id="save-exit" class="pause-exit"><span class="pause-button-title">Guardar y salir</span><span class="pause-button-note">Guardar el mundo y volver al inicio</span></button>
      </div>
      <div id="pause-side" class="pause-side">
        <div class="pause-side-title">EN ESTA PARTIDA</div>
        <div class="pause-info-card"><div class="pause-info-label">PROGRESO</div><div class="pause-info-value">En pausa</div><div class="pause-info-note">El mundo se reanuda cuando vuelvas a la partida</div></div>
        <div class="pause-info-card"><div class="pause-info-label">CONTROLES</div><div class="pause-info-value">Controles táctiles</div><div class="pause-info-note">Los botones mantienen sus acciones y áreas táctiles amplias</div></div>
        <div class="pause-footer">MINEFADE · AVENTURA A TU RITMO</div>
      </div>
    </div>
  </div>
</div>
<div id="mod-ui-panel" class="panel">
  <div class="mod-ui-title">INTERFACES DE MODS</div>
  <div id="mod-ui-list"></div>
  <div class="inventory-actions"><button id="mod-ui-back">Volver a pausa</button></div>
</div>
<div id="pause-settings-panel" class="panel">
  <div class="workbench-title">AJUSTES RÁPIDOS</div>
  <div class="actions"><button id="toggle-water">Ondas de agua</button><button id="toggle-shadows">Sombras</button></div>
  <div class="actions"><button id="toggle-lod">LOD: Activar / desactivar</button><button id="toggle-rain">Lluvia</button></div>
  <div class="actions"><button id="toggle-animations">Animaciones</button><button id="toggle-stats">FPS: mostrar / ocultar</button></div>
  <div class="actions"><button id="toggle-minimap">Minimapa: mostrar / ocultar</button><button id="map-shape">Forma: cuadrado / circular</button></div>
  <div class="actions"><button id="map-position">Mover minimapa</button></div>
  <div class="render-distance-control">
    <div class="render-distance-heading">DISTANCIA DE RENDERIZADO</div>
    <div class="render-distance-row"><button id="render-distance-down">−</button><div id="render-distance-value">8 chunks</div><button id="render-distance-up">+</button></div>
    <div class="render-distance-note">Ajustable de 2 a 16 chunks</div>
  </div>
  <div class="inventory-actions"><button id="pause-settings-close">Volver</button></div>
</div>
<div id="starter-chest-panel" class="panel">
  <div class="container-title">COFRE · 27 ESPACIOS</div>
  <div id="starter-chest-items" class="container-grid"></div>
  <div class="actions">
    <button id="starter-chest-take">Recoger todo</button>
    <button id="container-put">Guardar selección</button>
    <button id="starter-chest-close">Cerrar</button>
  </div>
</div>
<div id="death-panel" class="panel">
  <div class="death-title">HAS MUERTO</div>
  <div class="death-subtitle">Tu aventura continúa. Puedes volver al mundo.</div>
  <div class="actions"><button id="respawn">Reaparecer</button><button id="death-exit">Guardar y salir</button></div>
</div>
<div id="chat-message"></div>
</body>
</rml>
)RML";
}

double RmlUiRuntime::AndroidSystemInterface::GetElapsedTime() {
    const auto elapsed = std::chrono::steady_clock::now() - kStartTime;
    return std::chrono::duration<double>(elapsed).count();
}

bool RmlUiRuntime::AndroidSystemInterface::LogMessage(Rml::Log::Type type, const Rml::String& message) {
    gLastRmlLogMessage = message;
    const int priority = type == Rml::Log::LT_ERROR ? ANDROID_LOG_ERROR :
                        type == Rml::Log::LT_WARNING ? ANDROID_LOG_WARN : ANDROID_LOG_INFO;
    __android_log_print(priority, kTag, "%s", message.c_str());
    return true;
}

void RmlUiRuntime::MemoryOnlyFileInterface::SetAllowedRoots(
        const std::vector<std::filesystem::path>& roots) {
    allowedRoots_.clear();
    activeRoot_.clear();
    for (const auto& root : roots) {
        std::error_code error;
        const std::filesystem::path canonical = std::filesystem::weakly_canonical(root, error);
        if (error || !std::filesystem::is_directory(canonical, error) || error) continue;
        allowedRoots_.push_back(canonical);
    }
    std::sort(allowedRoots_.begin(), allowedRoots_.end());
    allowedRoots_.erase(std::unique(allowedRoots_.begin(), allowedRoots_.end()), allowedRoots_.end());
}

bool RmlUiRuntime::MemoryOnlyFileInterface::SetActiveRootForPath(
        const std::filesystem::path& path) {
    std::error_code error;
    const std::filesystem::path canonical = std::filesystem::weakly_canonical(path, error);
    if (error) return false;
    for (const auto& root : allowedRoots_) {
        const std::filesystem::path relative = canonical.lexically_relative(root);
        if (!relative.empty() && !relative.is_absolute() && *relative.begin() != "..") {
            activeRoot_ = root;
            return true;
        }
    }
    return false;
}

bool RmlUiRuntime::MemoryOnlyFileInterface::ResolveAllowedPath(
        const std::filesystem::path& requested,
        std::filesystem::path& resolved) const {
    if (requested.empty() || allowedRoots_.empty()) return false;
    const std::vector<std::filesystem::path> roots = activeRoot_.empty()
        ? allowedRoots_ : std::vector<std::filesystem::path>{activeRoot_};
    std::vector<std::filesystem::path> candidates;
    if (requested.is_absolute()) candidates.push_back(requested);
    else {
        candidates.reserve(roots.size() * 2u);
        for (const auto& root : roots) {
            candidates.push_back(root / requested);
            candidates.push_back(root / "assets" / "ui" / requested);
        }
    }
    for (const auto& candidate : candidates) {
        std::error_code error;
        const std::filesystem::path canonical = std::filesystem::weakly_canonical(candidate, error);
        if (error || !std::filesystem::is_regular_file(canonical, error) || error) continue;
        std::string extension = canonical.extension().string();
        std::transform(extension.begin(), extension.end(), extension.begin(),
            [](unsigned char value) { return static_cast<char>(std::tolower(value)); });
        if (extension != ".rml" && extension != ".rcss" &&
            extension != ".ttf" && extension != ".otf" && extension != ".rgba") continue;
        for (const auto& root : roots) {
            const std::filesystem::path relative = canonical.lexically_relative(root);
            if (relative.empty() || relative.is_absolute() || *relative.begin() == "..") continue;
            const std::uintmax_t maximumBytes =
                (extension == ".ttf" || extension == ".otf") ? 8u * 1024u * 1024u :
                extension == ".rgba" ? 1024u : 512u * 1024u;
            const std::uintmax_t bytes = std::filesystem::file_size(canonical, error);
            if (error || bytes == 0u || bytes > maximumBytes) break;
            resolved = canonical;
            return true;
        }
    }
    return false;
}

bool RmlUiRuntime::MemoryOnlyFileInterface::IsAllowedPath(
        const std::filesystem::path& path) const {
    std::filesystem::path resolved;
    return ResolveAllowedPath(path, resolved);
}

bool RmlUiRuntime::MemoryOnlyFileInterface::ReadRgbaTexture(
        const std::string& source, std::vector<std::uint8_t>& pixels,
        int& width, int& height) const {
    std::string rawPath = source;
    constexpr char modPrefix[] = "minefade://mod/";
    if (rawPath.rfind(modPrefix, 0u) == 0u) rawPath.erase(0u, sizeof(modPrefix) - 1u);
    else if (rawPath.rfind("file://", 0u) == 0u) rawPath.erase(0u, 7u);
    if (rawPath.find("://") != std::string::npos || rawPath.size() > 1024u) return false;
    std::filesystem::path resolved;
    if (!ResolveAllowedPath(std::filesystem::path(rawPath), resolved)) return false;
    std::string extension = resolved.extension().string();
    std::transform(extension.begin(), extension.end(), extension.begin(),
        [](unsigned char value) { return static_cast<char>(std::tolower(value)); });
    if (extension != ".rgba") return false;
    std::error_code error;
    if (std::filesystem::file_size(resolved, error) != 1024u || error) return false;
    std::ifstream input(resolved, std::ios::binary);
    if (!input) return false;
    pixels.assign(1024u, 0u);
    input.read(reinterpret_cast<char*>(pixels.data()), 1024);
    if (input.gcount() != 1024 || input.bad()) {
        pixels.clear();
        return false;
    }
    width = 16;
    height = 16;
    return true;
}

Rml::FileHandle RmlUiRuntime::MemoryOnlyFileInterface::Open(const Rml::String& path) {
    std::string rawPath = path;
    if (rawPath.rfind("file://", 0u) == 0u) rawPath.erase(0u, 7u);
    if (rawPath.find("://") != std::string::npos || rawPath.size() > 1024u) return 0u;
    std::filesystem::path resolved;
    if (!ResolveAllowedPath(std::filesystem::path(rawPath), resolved)) {
        __android_log_print(ANDROID_LOG_WARN, kTag,
                            "Blocked RmlUi resource outside enabled mod packages: %s",
                            path.c_str());
        return 0u;
    }
    auto data = std::make_unique<FileData>();
    data->stream.open(resolved, std::ios::binary);
    if (!data->stream) return 0u;
    data->stream.seekg(0, std::ios::end);
    const std::streamoff length = data->stream.tellg();
    if (length <= 0) return 0u;
    data->size = static_cast<std::size_t>(length);
    data->stream.seekg(0, std::ios::beg);
    if (!data->stream) return 0u;
    for (std::size_t attempt = 0u; attempt < 1024u; ++attempt) {
        const Rml::FileHandle handle = nextFileHandle_++;
        if (nextFileHandle_ == 0u) nextFileHandle_ = 1u;
        if (handle == 0u || openFiles_.find(handle) != openFiles_.end()) continue;
        openFiles_.emplace(handle, std::move(data));
        return handle;
    }
    return 0u;
}

void RmlUiRuntime::MemoryOnlyFileInterface::Close(Rml::FileHandle file) {
    if (file != 0u) openFiles_.erase(file);
}

std::size_t RmlUiRuntime::MemoryOnlyFileInterface::Read(
        void* buffer, std::size_t size, Rml::FileHandle file) {
    const auto found = openFiles_.find(file);
    if (found == openFiles_.end() || buffer == nullptr || size == 0u) return 0u;
    FileData& data = *found->second;
    const std::size_t safeSize = std::min(
        size, static_cast<std::size_t>(std::numeric_limits<std::streamsize>::max()));
    data.stream.read(static_cast<char*>(buffer), static_cast<std::streamsize>(safeSize));
    const std::streamsize count = data.stream.gcount();
    return count > 0 ? static_cast<std::size_t>(count) : 0u;
}

bool RmlUiRuntime::MemoryOnlyFileInterface::Seek(
        Rml::FileHandle file, long offset, int origin) {
    const auto found = openFiles_.find(file);
    if (found == openFiles_.end()) return false;
    std::ios_base::seekdir direction;
    if (origin == SEEK_SET) direction = std::ios::beg;
    else if (origin == SEEK_CUR) direction = std::ios::cur;
    else if (origin == SEEK_END) direction = std::ios::end;
    else return false;
    found->second->stream.clear();
    found->second->stream.seekg(static_cast<std::streamoff>(offset), direction);
    return static_cast<bool>(found->second->stream);
}

std::size_t RmlUiRuntime::MemoryOnlyFileInterface::Tell(Rml::FileHandle file) {
    const auto found = openFiles_.find(file);
    if (found == openFiles_.end()) return 0u;
    const std::streampos position = found->second->stream.tellg();
    return position < std::streampos(0) ? 0u : static_cast<std::size_t>(position);
}

void RmlUiRuntime::ActionListener::ProcessEvent(Rml::Event& event) {
    event.StopPropagation();
    __android_log_print(ANDROID_LOG_INFO, kTag, "HUD click action: %s", action_.c_str());
    if (callback_) callback_(action_);
}

bool RmlUiRuntime::Initialise(int width, int height, float displayDensity, ActionCallback callback) {
    Shutdown();
    lastError_.clear();
    gLastRmlLogMessage.clear();
    width_ = width > 0 ? width : 1;
    height_ = height > 0 ? height : 1;
    density_ = displayDensity > 0.25f ? displayDensity : 1.0f;
    callback_ = std::move(callback);

    if (!renderer_.Initialise()) {
        lastError_ = renderer_.LastError().empty()
            ? "No se pudo inicializar el backend OpenGL ES de RmlUi."
            : renderer_.LastError();
        __android_log_print(ANDROID_LOG_ERROR, kTag, "%s", lastError_.c_str());
        return false;
    }
    if(!blockAtlasPixels_.empty())
        renderer_.SetBlockAtlas(blockAtlasPixels_.data(),blockAtlasPixels_.size(),
                                blockAtlasWidth_,blockAtlasHeight_);

    Rml::SetSystemInterface(&system_);
    Rml::SetRenderInterface(&renderer_);
    Rml::SetFileInterface(&fileInterface_);
    if (!Rml::Initialise()) {
        lastError_ = "Rml::Initialise() rechazó las interfaces Android.";
        if (!gLastRmlLogMessage.empty()) lastError_ += " Detalle: " + gLastRmlLogMessage;
        __android_log_print(ANDROID_LOG_ERROR, kTag, "%s", lastError_.c_str());
        renderer_.Shutdown();
        return false;
    }
    rmlInitialised_ = true;

    fontData_.clear();
    const char* fontPaths[] = {"/system/fonts/Roboto-Regular.ttf", "/system/fonts/NotoSans-Regular.ttf"};
    for (const char* path : fontPaths) {
        std::ifstream font(path, std::ios::binary);
        if (!font) continue;
        fontData_.assign(std::istreambuf_iterator<char>(font), std::istreambuf_iterator<char>());
        if (!fontData_.empty()) break;
    }
    if (!fontData_.empty()) {
        const Rml::Span<const Rml::byte> fontSpan(fontData_.data(), fontData_.size());
        if (!Rml::LoadFontFace(fontSpan, "Roboto", Rml::Style::FontStyle::Normal,
                               Rml::Style::FontWeight::Normal, true)) {
            __android_log_print(ANDROID_LOG_WARN, kTag, "The Android system font could not be registered with RmlUi");
        }
    } else {
        __android_log_print(ANDROID_LOG_ERROR, kTag, "No readable Android system font was found; RmlUi text may be unavailable");
    }

    context_ = Rml::CreateContext("minefade_hud", {width_, height_}, &renderer_);
    if (context_ == nullptr) {
        lastError_ = "RmlUi no pudo crear el contexto táctil.";
        if (!gLastRmlLogMessage.empty()) lastError_ += " Detalle: " + gLastRmlLogMessage;
        __android_log_print(ANDROID_LOG_ERROR, kTag, "%s", lastError_.c_str());
        Rml::Shutdown();
        rmlInitialised_ = false;
        renderer_.Shutdown();
        return false;
    }
    context_->SetDensityIndependentPixelRatio(displayDensity > 0.25f ? displayDensity : 1.0f);
    std::string hudMarkup = kHudDocument;
    if (!showStats_) {
        const std::string statsRule = "#stats { color:";
        const std::size_t statsPosition = hudMarkup.find(statsRule);
        if (statsPosition != std::string::npos)
            hudMarkup.replace(statsPosition, statsRule.size(), "#stats { display: none; color:");
    }
    if (leftHanded_) {
        const auto replaceStyle = [&hudMarkup](const std::string& from, const std::string& to) {
            const std::size_t position = hudMarkup.find(from);
            if (position != std::string::npos) hudMarkup.replace(position, from.size(), to);
        };
        replaceStyle("left: 14dp; bottom: 54dp;", "right: 14dp; left: auto; bottom: 54dp;");
        replaceStyle("right: 22dp; bottom: 60dp;", "left: 22dp; right: auto; bottom: 60dp;");
        replaceStyle("right: 82dp; bottom: 65dp;", "left: 82dp; right: auto; bottom: 65dp;");
        replaceStyle("right: 24dp; bottom: 126dp;", "left: 24dp; right: auto; bottom: 126dp;");
    }
    document_ = nullptr;
    // The first enabled mod in deterministic package order may replace the
    // complete HUD. A malformed/incomplete override is closed and vanilla HUD
    // is loaded instead; it can never leave the game without core controls.
    for (const auto& overridePath : hudOverridePaths_) {
        if (!fileInterface_.SetActiveRootForPath(overridePath)) continue;
        gLastRmlLogMessage.clear();
        Rml::ElementDocument* candidate = context_->LoadDocument(overridePath.string());
        if (candidate == nullptr) {
            fileInterface_.ClearActiveRoot();
            continue;
        }
        const bool hasCoreControls =
            candidate->GetElementById("quickbar") != nullptr &&
            candidate->GetElementById("inventory-panel") != nullptr &&
            candidate->GetElementById("pause-panel") != nullptr;
        if (!hasCoreControls) {
            candidate->Close();
            fileInterface_.ClearActiveRoot();
            __android_log_print(ANDROID_LOG_WARN, kTag,
                "Ignoring mod HUD override without quickbar/inventory/pause core elements");
            continue;
        }
        // Keep the mod root active while RmlUi lazily resolves its images and stylesheets.
        hudOverrideActiveRoot_ = true;
        document_ = candidate;
        __android_log_print(ANDROID_LOG_INFO, kTag,
            "Loaded a validated full HUD override from an enabled mod");
        break;
    }
    if (document_ == nullptr)
        document_ = context_->LoadDocumentFromMemory(hudMarkup, "minefade://hud.rml");
    if (document_ == nullptr) {
        const std::string primaryError = gLastRmlLogMessage;
        lastError_ = "El HUD principal RmlUi no pudo cargarse; se activará el único HUD Android de recuperación.";
        if (!primaryError.empty()) lastError_ += " Diagnóstico: " + primaryError;
        __android_log_print(ANDROID_LOG_ERROR, kTag, "%s", lastError_.c_str());
        Rml::RemoveContext("minefade_hud");
        context_ = nullptr;
        if (rmlInitialised_) Rml::Shutdown();
        rmlInitialised_ = false;
        renderer_.Shutdown();
        return false;
    }

    AttachAction("chat", "chat");
    AttachAction("minimap", "map-toggle");
    AttachAction("world-map-close", "map-close");
    AttachAction("respawn", "respawn");
    AttachAction("death-exit", "save-exit");
    AttachAction("inventory", "inventory");
    AttachAction("inventory-close", "inventory-close");
    AttachAction("inventory-split", "inventory-split");
    AttachAction("inventory-drop", "inventory-drop");
    AttachAction("crafting-close", "crafting-close");
    AttachAction("craft-planks", "craft-planks");
    AttachAction("craft-sticks", "craft-sticks");
    AttachAction("craft-table", "craft-table");
    AttachAction("craft-wooden-pickaxe", "craft-wooden-pickaxe");
    AttachAction("craft-wooden-axe", "craft-wooden-axe");
    AttachAction("craft-wooden-shovel", "craft-wooden-shovel");
    AttachAction("craft-wooden-sword", "craft-wooden-sword");
    AttachAction("jump", "jump");
    AttachAction("crouch", "crouch");
    AttachAction("attack", "attack");
    AttachHoldAction("eat", "eat-hold-start", "eat-hold-end");
    AttachAction("eat", "eat");
    AttachAction("starter-chest-open", "starter-chest-open");
    AttachAction("starter-chest-close", "starter-chest-close");
    AttachAction("starter-chest-take", "starter-chest-take");
    AttachAction("container-put", "container-put");
    for (int slot = 0; slot < 9; ++slot) {
        const std::string id = "slot-" + std::to_string(slot);
        AttachAction(id.c_str(), id.c_str());
    }
    AttachAction("pause", "pause");
    AttachAction("perspective", "perspective");
    AttachAction("resume", "resume");
    AttachAction("save", "save");
    AttachAction("save-exit", "save-exit");
    AttachAction("craft-search", "craft-search");
    AttachAction("craft-only-available", "craft-only-available");
    AttachAction("craft-favorites-only", "craft-favorites-only");
    AttachAction("pause-settings", "pause-settings");
    AttachAction("hud-layout-open", "hud-layout-open");
    AttachAction("mod-ui-open", "mod-ui-open");
    AttachAction("mod-ui-back", "mod-ui-back");
    AttachAction("pause-settings-close", "pause-settings-close");
    AttachAction("toggle-water", "toggle-water");
    AttachAction("toggle-lod", "toggle-lod");
    AttachAction("toggle-shadows", "toggle-shadows");
    AttachAction("toggle-rain", "toggle-rain");
    AttachAction("toggle-animations", "toggle-animations");
    AttachAction("toggle-minimap", "toggle-minimap");
    AttachAction("map-shape", "map-shape");
    AttachAction("map-position", "map-position");
    AttachAction("render-distance-down", "render-distance-down");
    AttachAction("render-distance-up", "render-distance-up");
    AttachAction("toggle-stats", "toggle-stats");
    AttachAction("craft-filter-all", "craft-filter-all");
    AttachAction("craft-filter-basic", "craft-filter-basic");
    AttachAction("craft-filter-building", "craft-filter-building");
    AttachAction("craft-filter-mechanisms", "craft-filter-mechanisms");
    AttachAction("craft-filter-minerals", "craft-filter-minerals");
    AttachAction("craft-filter-tools", "craft-filter-tools");
    AttachAction("craft-filter-mods", "craft-filter-mods");
    document_->Show();
    context_->Update();
    ready_ = true;
    ApplyResponsiveLayout();
    SetMinimapShape(minimapShape_);
    __android_log_print(ANDROID_LOG_INFO, kTag, "RmlUi %s initialised with OpenGL ES backend",
                        Rml::GetVersion().c_str());
    return true;
}

void RmlUiRuntime::AttachHoldAction(const char* elementId, const char* beginAction, const char* endAction) {
    if (document_ == nullptr) return;
    Rml::Element* element = document_->GetElementById(elementId);
    if (element == nullptr) return;
    const std::string id = elementId;
    if (std::find(holdActionElementIds_.begin(), holdActionElementIds_.end(), id) ==
            holdActionElementIds_.end())
        holdActionElementIds_.push_back(id);
    holdListeners_.push_back(std::make_unique<ActionListener>(callback_, beginAction));
    element->AddEventListener("mousedown", holdListeners_.back().get());
    holdListeners_.push_back(std::make_unique<ActionListener>(callback_, endAction));
    element->AddEventListener("mouseup", holdListeners_.back().get());
}

void RmlUiRuntime::AttachAction(const char* elementId, const char* action) {
    if (document_ == nullptr) return;
    Rml::Element* element = document_->GetElementById(elementId);
    if (element == nullptr) return;
    touchActionByElementId_[elementId] = action;
    listeners_.push_back(std::make_unique<ActionListener>(callback_, action));
    element->AddEventListener("click", listeners_.back().get());
}

void RmlUiRuntime::Shutdown() {
    if (hudOverrideActiveRoot_) {
        fileInterface_.ClearActiveRoot();
        hudOverrideActiveRoot_ = false;
    }
    ready_ = false;
    // Context/document destruction invokes listener detach callbacks, so listeners must outlive it.
    if (activeModDocument_ != nullptr) {
        activeModDocument_->Close();
        activeModDocument_ = nullptr;
    }
    modDocumentClosePending_ = false;
    fileInterface_.ClearActiveRoot();
    document_ = nullptr;
    if (context_ != nullptr) {
        Rml::RemoveContext("minefade_hud");
        context_ = nullptr;
    }
    listeners_.clear();
    holdListeners_.clear();
    touchActionByElementId_.clear();
    holdActionElementIds_.clear();
    touchCapturedAction_.clear();
    touchCapturedElementId_.clear();
    touchActionPointerId_ = -1;
    directTouchCaptured_ = false;
    inventoryListeners_.clear();
    inventoryCatalogListeners_.clear();
    craftingFavoriteListeners_.clear();
    craftingTransferListeners_.clear();
    inventoryFavoriteListeners_.clear();
    inventoryTransferListeners_.clear();
    craftingListeners_.clear();
    containerListeners_.clear();
    modListListeners_.clear();
    modDocumentListeners_.clear();
    // RmlUi requires its contexts to be destroyed before Shutdown and the render interface to outlive it.
    if (rmlInitialised_) Rml::Shutdown();
    rmlInitialised_ = false;
    fontData_.clear();
    mouseCaptured_ = false;
    mousePointerId_ = -1;
    lastRenderedMinimapData_.clear();
    lastRenderedMinimapCoordinates_.clear();
    lastRenderedWorldMapMarkup_.clear();
    lastRenderedWorldMapCoordinates_.clear();
    lastRenderedMapFacing_.clear();
    mapExpanded_ = false;
    minimapVisible_ = true;
    overlayPanelsVisible_.clear();
    renderer_.Shutdown();
}

void RmlUiRuntime::SetBlockAtlas(const std::uint8_t* pixels,std::size_t bytes,
                                     int width,int height) {
    if (pixels == nullptr ||
        width != static_cast<int>(kBlockAtlasWidth) ||
        height != static_cast<int>(kBlockAtlasHeight) ||
        bytes < kBlockAtlasByteCount) {
        __android_log_print(ANDROID_LOG_ERROR, kTag,
            "Rejected block atlas: %dx%d bytes=%zu; expected %zux%zu bytes=%zu",
            width, height, bytes, kBlockAtlasWidth, kBlockAtlasHeight,
            kBlockAtlasByteCount);
        blockAtlasPixels_.clear();
        blockAtlasWidth_ = blockAtlasHeight_ = 0;
        return;
    }
    blockAtlasPixels_.assign(pixels, pixels + kBlockAtlasByteCount);
    blockAtlasWidth_ = width;
    blockAtlasHeight_ = height;
}

void RmlUiRuntime::Resize(int width, int height) {
    width_ = width > 0 ? width : 1;
    height_ = height > 0 ? height : 1;
    renderer_.SetViewport(width_, height_);
    if (context_ != nullptr) {
        context_->SetDimensions({width_, height_});
        ApplyResponsiveLayout();
    }
}

bool RmlUiRuntime::IsInMovementPad(float x, float y) const {
    const float widthDp = static_cast<float>(width_) / density_;
    const float heightDp = static_cast<float>(height_) / density_;
    const float sizePx = 132.0f * density_;
    const float left = std::clamp(hudControlLayout_[0], 0.0f, 1.0f) *
        std::max(0.0f, widthDp - 132.0f) * density_;
    const float top = std::clamp(hudControlLayout_[1], 0.0f, 1.0f) *
        std::max(0.0f, heightDp - 132.0f) * density_;
    return x >= left && x <= left + sizePx &&
           y >= top && y <= top + sizePx;
}

bool RmlUiRuntime::MovementVectorAt(float x, float y, float& moveX, float& moveY) const {
    moveX = 0.0f;
    moveY = 0.0f;
    const float widthDp = static_cast<float>(width_) / density_;
    const float heightDp = static_cast<float>(height_) / density_;
    const float size = 132.0f * density_;
    const float left = std::clamp(hudControlLayout_[0], 0.0f, 1.0f) *
        std::max(0.0f, widthDp - 132.0f) * density_;
    const float top = std::clamp(hudControlLayout_[1], 0.0f, 1.0f) *
        std::max(0.0f, heightDp - 132.0f) * density_;
    const float button = 42.0f * density_;
    const float offset = 45.0f * density_;
    const auto hit = [x, y, button](float l, float t) {
        return x >= l && x <= l + button && y >= t && y <= t + button;
    };
    if (hit(left + offset, top + 2.0f * density_)) { moveY = 1.0f; return true; }
    if (hit(left + offset, top + size - button - 2.0f * density_)) { moveY = -1.0f; return true; }
    if (hit(left + 2.0f * density_, top + offset)) { moveX = -1.0f; return true; }
    if (hit(left + size - button - 2.0f * density_, top + offset)) { moveX = 1.0f; return true; }
    return false;
}

bool RmlUiRuntime::CrouchButtonAt(float x, float y) const {
    const float widthDp = static_cast<float>(width_) / density_;
    const float heightDp = static_cast<float>(height_) / density_;
    const float left = std::clamp(hudControlLayout_[0], 0.0f, 1.0f) *
        std::max(0.0f, widthDp - 132.0f) * density_;
    const float top = std::clamp(hudControlLayout_[1], 0.0f, 1.0f) *
        std::max(0.0f, heightDp - 132.0f) * density_;
    const float startX = left + 45.0f * density_;
    const float startY = top + 45.0f * density_;
    const float button = 42.0f * density_;
    return x >= startX && x <= startX + button && y >= startY && y <= startY + button;
}

bool RmlUiRuntime::Touch(int action, int pointerId, float x, float y) {
    if (!ready_ || context_ == nullptr) return true;

    const auto findControlAt = [this](float touchX, float touchY) -> Rml::Element* {
        const Rml::Vector2f point(touchX, touchY);
        Rml::Element* hit = context_->GetElementAtPoint(point);
        Rml::Element* control = nullptr;
        if (hit != nullptr) {
            const std::string hitId = hit->GetId();
            // RmlUi's Closest() searches ancestors, not the hit element itself.
            // Use a directly actionable element first so button padding is tappable too.
            if (touchActionByElementId_.find(hitId) != touchActionByElementId_.end()) {
                control = hit;
            } else {
                control = hit->Closest("button");
            }
        }
        // The minimap is intentionally a div because it contains a live tile grid.
        if (control == nullptr && hit != nullptr)
            control = hit->Closest("#minimap");
        return control;
    };
    const auto hasDirectAction = [this](const Rml::Element* element) {
        if (element == nullptr) return false;
        const std::string id = element->GetId();
        return touchActionByElementId_.find(id) != touchActionByElementId_.end() &&
            std::find(holdActionElementIds_.begin(), holdActionElementIds_.end(), id) ==
                holdActionElementIds_.end();
    };

    if (action == 0) {
        const int px = static_cast<int>(x);
        const int py = static_cast<int>(y);
        context_->ProcessMouseMove(px, py, 0);
        Rml::Element* control = findControlAt(x, y);

        // A second finger may continue camera movement or use a dynamic inventory
        // entry, but it cannot steal or double-fire a core HUD button already held.
        if (directTouchCaptured_ && touchActionPointerId_ != pointerId &&
                hasDirectAction(control)) {
            return false;
        }

        if (mousePointerId_ >= 0 && mousePointerId_ != pointerId) {
            // RmlUi has one virtual mouse. Consume another UI tap instead of
            // turning it into a world action or releasing the first finger.
            return control == nullptr;
        }

        if (hasDirectAction(control)) {
            touchCapturedElementId_ = control->GetId();
            touchCapturedAction_ = touchActionByElementId_.at(touchCapturedElementId_);
            touchActionPointerId_ = pointerId;
            directTouchCaptured_ = true;
            __android_log_print(ANDROID_LOG_INFO, kTag,
                "HUD touch captured directly: id=%s action=%s pointer=%d x=%d y=%d",
                touchCapturedElementId_.c_str(), touchCapturedAction_.c_str(),
                pointerId, px, py);
            return false;
        }

        if (control == nullptr) {
            mouseCaptured_ = false;
            mousePointerId_ = -1;
            return true;
        }

        // Dynamic controls (inventory rows, recipes and mod documents) keep
        // RmlUi's normal virtual mouse event path and their existing listeners.
        context_->ProcessMouseButtonDown(0, 0);
        mouseCaptured_ = true;
        mousePointerId_ = pointerId;
        __android_log_print(ANDROID_LOG_INFO, kTag,
            "HUD touch captured by RmlUi: id=%s pointer=%d x=%d y=%d",
            control->GetId().c_str(), pointerId, px, py);
        return false;
    }

    // Static HUD actions are dispatched only by the pointer that began the
    // press, and only if it is released over the same control. Cancel never fires.
    if (directTouchCaptured_ && touchActionPointerId_ == pointerId) {
        if (action == 2) {
            context_->ProcessMouseMove(static_cast<int>(x), static_cast<int>(y), 0);
            return false;
        }
        if (action == 3 || action == 1) {
            const bool releasedNormally = action == 1;
            Rml::Element* releasedControl = releasedNormally ? findControlAt(x, y) : nullptr;
            const bool sameControl = releasedControl != nullptr &&
                releasedControl->GetId() == touchCapturedElementId_;
            const std::string dispatchedAction = touchCapturedAction_;
            directTouchCaptured_ = false;
            touchActionPointerId_ = -1;
            touchCapturedAction_.clear();
            touchCapturedElementId_.clear();
            if (sameControl && callback_) {
                __android_log_print(ANDROID_LOG_INFO, kTag,
                    "HUD touch action dispatched: %s pointer=%d",
                    dispatchedAction.c_str(), pointerId);
                callback_(dispatchedAction);
            }
            return false;
        }
        return false;
    }

    // Preserve the legacy virtual mouse for generated/dynamic elements.
    if (mousePointerId_ != pointerId || !mouseCaptured_) return true;
    const int px = static_cast<int>(x);
    const int py = static_cast<int>(y);
    if (action == 3) {
        context_->ProcessMouseMove(-2, -2, 0);
        context_->ProcessMouseButtonUp(0, 0);
        mouseCaptured_ = false;
        mousePointerId_ = -1;
        return false;
    }

    context_->ProcessMouseMove(px, py, 0);
    if (action == 1) {
        context_->ProcessMouseButtonUp(0, 0);
        mouseCaptured_ = false;
        mousePointerId_ = -1;
        return false;
    }
    return false;
}

void RmlUiRuntime::SetVitals(float health, float hunger, int armorPieces,
                             std::uint32_t level, float xpProgress) {
    if (document_ == nullptr) return;
    const auto makePips = [](int filled, const char* onClass, const char* offClass,
                             const char* symbol) {
        std::string markup;
        for (int i = 0; i < 10; ++i) {
            markup += "<span class='";
            markup += i < filled ? onClass : offClass;
            markup += "'>";
            markup += symbol;
            markup += "</span>";
        }
        return markup;
    };
    const int armorPips = std::clamp(armorPieces * 2, 0, 10);
    const float healthPercent = std::clamp(health, 0.0f, 20.0f) * 5.0f;
    const float hungerPercent = std::clamp(hunger, 0.0f, 20.0f) * 5.0f;
    if (Rml::Element* element = document_->GetElementById("vitals-armor"))
        element->SetInnerRML(makePips(armorPips, "armor-on", "armor-off", "⬟"));
    if (Rml::Element* element = document_->GetElementById("vitals-health-fill"))
        element->SetProperty("width", std::to_string(healthPercent) + "%");
    if (Rml::Element* element = document_->GetElementById("vitals-hunger-fill"))
        element->SetProperty("width", std::to_string(hungerPercent) + "%");
    if (Rml::Element* element = document_->GetElementById("vitals-level"))
        element->SetInnerRML("NV " + std::to_string(level));
    if (Rml::Element* element = document_->GetElementById("vitals-xp")) {
        if (Rml::Element* fill = element->GetFirstChild()) {
            const float percent = std::clamp(xpProgress, 0.0f, 1.0f) * 100.0f;
            fill->SetProperty("width", std::to_string(percent) + "%");
        }
    }
}

void RmlUiRuntime::SetLeftHanded(bool enabled) {
    leftHanded_ = enabled;
    ApplyResponsiveLayout();
}

void RmlUiRuntime::SetHudControlLayout(const std::array<float, 12>& values) {
    for (std::size_t i = 0; i < hudControlLayout_.size(); ++i) {
        const float value = std::isfinite(values[i]) ? values[i] : 0.0f;
        hudControlLayout_[i] = std::clamp(value, 0.0f, 1.0f);
    }
    ApplyResponsiveLayout();
}

void RmlUiRuntime::ApplyResponsiveLayout() {
    if (document_ == nullptr || density_ <= 0.0f) return;

    constexpr float kSafeMarginDp = 10.0f;
    constexpr float kVitalsRailDp = 76.0f;
    constexpr float kVitalsGapDp = 8.0f;
    constexpr float kGapDp = 3.0f;
    constexpr float kOuterPaddingDp = 4.0f;
    constexpr float kFixedQuickbarDp = 8.0f * kGapDp + 2.0f * kOuterPaddingDp + 2.0f;
    constexpr float kSlotCount = 9.0f;
    constexpr float kPadSizeDp = 132.0f;
    constexpr float kJumpSizeDp = 48.0f;
    constexpr float kQuickbarHeightDp = 44.0f;
    constexpr float kTopbarWidthDp = 340.0f;
    constexpr float kTopbarHeightDp = 38.0f;
    constexpr float kMinimapWidthDp = 102.0f;
    constexpr float kMinimapHeightDp = 112.0f;
    constexpr float kVitalsWidthDp = 76.0f;
    constexpr float kVitalsHeightDp = 58.0f;

    const float surfaceWidthDp = static_cast<float>(width_) / density_;
    const float surfaceHeightDp = static_cast<float>(height_) / density_;
    // The EGL surface includes Android's landscape navigation strip. Reserve
    // its 48dp width so controls remain inside the touchable app window.
    const float landscapeNavigationInsetDp = width_ > height_ ? 48.0f : 0.0f;
    const float effectiveWidthDp = std::max(0.0f, surfaceWidthDp - landscapeNavigationInsetDp);
    const auto positionX = [this, effectiveWidthDp](std::size_t group, float widthDp) {
        const float maximum = std::max(0.0f, effectiveWidthDp - widthDp);
        return std::clamp(hudControlLayout_[group * 2], 0.0f, 1.0f) * maximum;
    };
    const auto positionY = [this, surfaceHeightDp](std::size_t group, float heightDp) {
        const float maximum = std::max(0.0f, surfaceHeightDp - heightDp);
        return std::clamp(hudControlLayout_[group * 2 + 1], 0.0f, 1.0f) * maximum;
    };
    const auto applyAbsolute = [](Rml::Element* element, float left, float top) {
        if (element == nullptr) return;
        element->SetProperty("left", std::to_string(left) + "dp");
        element->SetProperty("right", "auto");
        element->SetProperty("top", std::to_string(top) + "dp");
        element->SetProperty("bottom", "auto");
        element->SetProperty("margin-left", "0dp");
        element->SetProperty("margin-top", "0dp");
    };

    applyAbsolute(document_->GetElementById("movement-pad"),
                  positionX(0u, kPadSizeDp), positionY(0u, kPadSizeDp));
    applyAbsolute(document_->GetElementById("jump"),
                  positionX(1u, kJumpSizeDp), positionY(1u, kJumpSizeDp));
    applyAbsolute(document_->GetElementById("topbar"),
                  positionX(3u, kTopbarWidthDp), positionY(3u, kTopbarHeightDp));
    applyAbsolute(document_->GetElementById("minimap"),
                  std::max(kSafeMarginDp, effectiveWidthDp - kMinimapWidthDp - kSafeMarginDp),
                  54.0f);
    applyAbsolute(document_->GetElementById("vitals"),
                  positionX(5u, kVitalsWidthDp), positionY(5u, kVitalsHeightDp));

    const float availableWidthDp = std::max(
        0.0f, effectiveWidthDp - 2.0f * kSafeMarginDp - kVitalsRailDp - kVitalsGapDp);
    const float computedSlotWidth = (availableWidthDp - kFixedQuickbarDp) / kSlotCount;
    const float slotWidth = std::clamp(computedSlotWidth, 16.0f, 30.0f);
    const float barWidth = kSlotCount * slotWidth + kFixedQuickbarDp;
    const float quickbarRange = std::max(0.0f, availableWidthDp - barWidth);
    const float quickbarLeft = kSafeMarginDp + kVitalsRailDp + kVitalsGapDp +
        std::clamp(hudControlLayout_[4], 0.0f, 1.0f) * quickbarRange;
    const float quickbarTop = positionY(2u, kQuickbarHeightDp);

    if (Rml::Element* topbar = document_->GetElementById("topbar")) {
        topbar->SetProperty("width", std::to_string(kTopbarWidthDp) + "dp");
        topbar->SetProperty("height", std::to_string(kTopbarHeightDp) + "dp");
        topbar->SetProperty("pointer-events", "auto");
    }
    const char* tappableControls[] = {
        "starter-chest-open", "chat", "minimap", "inventory", "perspective",
        "pause", "jump", "crouch", "attack", "eat", "resume", "save",
        "save-exit", "world-map-close", "inventory-close", "inventory-split",
        "inventory-drop", "crafting-close", "craft-search", "craft-only-available",
        "craft-favorites-only", "respawn", "death-exit", "hud-layout-open"
    };
    for (const char* id : tappableControls) {
        if (Rml::Element* control = document_->GetElementById(id))
            control->SetProperty("pointer-events", "auto");
    }
    if (Rml::Element* jump = document_->GetElementById("jump")) {
        jump->SetProperty("width", std::to_string(kJumpSizeDp) + "dp");
        jump->SetProperty("height", std::to_string(kJumpSizeDp) + "dp");
        jump->SetProperty("border-radius", "14dp");
        jump->SetProperty("z-index", "8");
        jump->SetProperty("pointer-events", "auto");
    }
    if (Rml::Element* quickbar = document_->GetElementById("quickbar")) {
        quickbar->SetProperty("background", "transparent");
        quickbar->SetProperty("background-color", "transparent");
        quickbar->SetProperty("background-image", "none");
        quickbar->SetProperty("border", "0dp transparent");
        quickbar->SetProperty("border-radius", "0dp");
        quickbar->SetProperty("box-shadow", "none");
        quickbar->SetProperty("left", std::to_string(quickbarLeft) + "dp");
        quickbar->SetProperty("right", "auto");
        quickbar->SetProperty("top", std::to_string(quickbarTop) + "dp");
        quickbar->SetProperty("bottom", "auto");
        quickbar->SetProperty("width", std::to_string(barWidth) + "dp");
        quickbar->SetProperty("height", "42dp");
        quickbar->SetProperty("margin-left", "0dp");
        quickbar->SetProperty("margin-top", "0dp");
        quickbar->SetProperty("gap", std::to_string(kGapDp) + "dp");
        quickbar->SetProperty("padding", std::to_string(kOuterPaddingDp) + "dp");
    }
    if (Rml::Element* minimap = document_->GetElementById("minimap")) {
        minimap->SetProperty("background", "#10171de0");
        minimap->SetProperty("background-color", "#10171de0");
        minimap->SetProperty("border", "1dp #c5a477aa");
        minimap->SetProperty("width", "98dp");
        minimap->SetProperty("z-index", "12");
        minimap->SetProperty("pointer-events", "auto");
    }
    if (Rml::Element* minimapGrid = document_->GetElementById("minimap-grid")) {
        minimapGrid->SetProperty("background", "transparent");
        minimapGrid->SetProperty("background-color", "transparent");
    }
    if (Rml::Element* vitals = document_->GetElementById("vitals")) {
        vitals->SetProperty("width", std::to_string(kVitalsWidthDp) + "dp");
        vitals->SetProperty("background", "transparent");
        vitals->SetProperty("border", "0dp transparent");
        vitals->SetProperty("box-shadow", "none");
    }

    const std::string slotValue = std::to_string(slotWidth) + "dp";
    const std::string iconValue =
        std::to_string(std::clamp(slotWidth * 0.76f, 14.0f, 26.0f)) + "dp";
    for (int slot = 0; slot < 9; ++slot) {
        const std::string id = "slot-" + std::to_string(slot);
        if (Rml::Element* element = document_->GetElementById(id)) {
            element->SetProperty("flex", "0 0 " + slotValue);
            element->SetProperty("width", slotValue);
            element->SetProperty("min-width", slotValue);
            element->SetProperty("max-width", slotValue);
            element->SetProperty("height", "36dp");
            if (Rml::Element* icon = element->GetFirstChild()) {
                icon->SetProperty("width", iconValue);
                icon->SetProperty("height", iconValue);
            }
        }
    }

    const bool wideLandscape = width_ > height_ && effectiveWidthDp >= 520.0f;
    if (Rml::Element* layout = document_->GetElementById("inventory-layout"))
        layout->SetProperty("flex-direction", wideLandscape ? "row" : "column");
    if (Rml::Element* left = document_->GetElementById("inventory-left")) {
        left->SetProperty("width", wideLandscape ? "34%" : "100%");
        left->SetProperty("height", wideLandscape ? "100%" : "47%");
    }
    if (Rml::Element* right = document_->GetElementById("inventory-right")) {
        right->SetProperty("width", wideLandscape ? "63%" : "100%");
        right->SetProperty("height", wideLandscape ? "100%" : "47%");
    }

    // Android RmlUi flex percentage sizing collapsed nested pause content to
    // text width on some landscape surfaces. Use explicit native DP widths.
    const float pauseWidthDp = std::clamp(effectiveWidthDp - 32.0f, 280.0f, 560.0f);
    const float pauseContentWidthDp = std::max(240.0f, pauseWidthDp - 30.0f);
    const std::string pauseWidth = std::to_string(pauseWidthDp) + "dp";
    const std::string pauseContentWidth = std::to_string(pauseContentWidthDp) + "dp";
    if (Rml::Element* shell = document_->GetElementById("pause-shell")) {
        shell->SetProperty("left", std::to_string((effectiveWidthDp - pauseWidthDp) * 0.5f) + "dp");
        shell->SetProperty("right", "auto");
        shell->SetProperty("margin-left", "0dp");
        shell->SetProperty("width", pauseWidth);
        shell->SetProperty("min-width", pauseWidth);
        shell->SetProperty("max-width", pauseWidth);
        shell->SetProperty("box-sizing", "border-box");
        shell->SetProperty("display", "block");
    }
    const char* pauseContentIds[] = {
        "pause-heading", "pause-columns", "pause-main-actions", "pause-side"
    };
    for (const char* id : pauseContentIds) {
        if (Rml::Element* content = document_->GetElementById(id)) {
            content->SetProperty("display", "block");
            content->SetProperty("width", pauseContentWidth);
            content->SetProperty("min-width", pauseContentWidth);
            content->SetProperty("max-width", pauseContentWidth);
            content->SetProperty("box-sizing", "border-box");
        }
    }
    for (const char* id : {"resume", "pause-settings", "hud-layout-open", "mod-ui-open", "save-exit"}) {
        if (Rml::Element* button = document_->GetElementById(id)) {
            button->SetProperty("display", "block");
            button->SetProperty("width", pauseContentWidth);
            button->SetProperty("min-width", pauseContentWidth);
            button->SetProperty("max-width", pauseContentWidth);
            button->SetProperty("box-sizing", "border-box");
            button->SetProperty("margin-left", "0dp");
            button->SetProperty("margin-right", "0dp");
        }
    }
}

void RmlUiRuntime::UpdateAndRender() {
    if (!ready_ || context_ == nullptr) return;
    ScopedRmlUiGlState stateGuard;
    FinalizeModDocumentClose();
    context_->Update();
    context_->Render();
}

void RmlUiRuntime::SetControlMode(int) {
    // Kept for native ABI compatibility. Minefade 1.1.5 exposes one D-pad scheme.
    controlMode_ = 0;
}

void RmlUiRuntime::SetMinimapShape(int shape) {
    minimapShape_ = std::clamp(shape, 0, 1);
    if (document_ == nullptr) return;
    if (Rml::Element* grid = document_->GetElementById("minimap-grid")) {
        grid->SetProperty("border-radius", minimapShape_ == 1 ? "50%" : "5dp");
        grid->SetProperty("overflow", "hidden");
    }
}

void RmlUiRuntime::UpdateMinimapDisplay() {
    if (document_ == nullptr) return;
    const bool overlaysClear = overlayPanelsVisible_.empty();
    if (Rml::Element* minimap = document_->GetElementById("minimap")) {
        const bool show = minimapVisible_ && !mapExpanded_ && overlaysClear;
        minimap->SetProperty("background-color", "#10171d");
        minimap->SetProperty("display", show ? "flex" : "none");
    }
    if (Rml::Element* grid = document_->GetElementById("minimap-grid"))
        grid->SetProperty("background-color", "#342b22");
    if (Rml::Element* panel = document_->GetElementById("world-map-panel"))
        panel->SetProperty("display", (minimapVisible_ && mapExpanded_ && overlaysClear) ? "flex" : "none");
}

void RmlUiRuntime::SetMinimapVisible(bool visible) {
    minimapVisible_ = visible;
    if (!visible) mapExpanded_ = false;
    UpdateMinimapDisplay();
}

void RmlUiRuntime::SetMinimapPosition(int position) {
    // Keep the compact map in a predictable corner on every aspect ratio.
    // The old four-corner preference could place it over movement/gameplay UI.
    minimapPosition_ = 1;
    (void)position;
    if (document_ == nullptr) return;
    Rml::Element* minimap = document_->GetElementById("minimap");
    if (minimap == nullptr) return;
    minimap->SetProperty("left", "auto");
    const float rightInsetDp = width_ > height_ ? 58.0f : 10.0f;
    minimap->SetProperty("right", std::to_string(rightInsetDp) + "dp");
    minimap->SetProperty("top", "54dp");
    minimap->SetProperty("bottom", "auto");
}

void RmlUiRuntime::SetStatus(const std::string& status) {
    if (document_ == nullptr) return;
    if (Rml::Element* element = document_->GetElementById("stats")) element->SetInnerRML(status);
}

void RmlUiRuntime::SetTargetBlock(const std::string& name, float progress) {
    if (document_ == nullptr) return;
    Rml::Element* target = document_->GetElementById("target");
    Rml::Element* label = document_->GetElementById("target-name");
    Rml::Element* fill = document_->GetElementById("target-progress-fill");
    if (target == nullptr || label == nullptr || fill == nullptr) return;
    if (name.empty()) {
        target->SetProperty("display", "none");
        return;
    }
    label->SetInnerRML(name);
    target->SetProperty("display", "block");
    const float percent = std::clamp(progress, 0.0f, 1.0f) * 100.0f;
    fill->SetProperty("width", std::to_string(percent) + "%");
}

void RmlUiRuntime::SetSelectedItem(const std::string& markup) {
    if (document_ == nullptr) return;
    if (Rml::Element* element = document_->GetElementById("selected-item")) {
        element->SetInnerRML(markup);
        element->SetProperty("display", markup.empty() ? "none" : "flex");
    }
}

void RmlUiRuntime::SetPickupToast(const std::string& text) {
    if (document_ == nullptr) return;
    if (Rml::Element* element = document_->GetElementById("pickup")) {
        element->SetInnerRML(text);
        element->SetProperty("display", text.empty() ? "none" : "block");
    }
}

void RmlUiRuntime::SetPerspectiveEnabled(bool enabled) {
    if (document_ == nullptr) return;
    if (Rml::Element* element = document_->GetElementById("perspective")) {
        element->SetProperty("background-color", enabled ? "#d9e9a455" : "#1b2a3733");
        element->SetProperty("border", enabled ? "1dp #d9e9a4" : "1dp #b9c9d855");
    }
}

void RmlUiRuntime::SetCrouchEnabled(bool enabled) {
    if (document_ == nullptr) return;
    if (Rml::Element* element = document_->GetElementById("crouch")) {
        element->SetProperty("background-color", enabled ? "#8bbf75ee" : "#20394ce8");
        element->SetProperty("border", enabled ? "2dp #e2ffb0" : "1dp #c3d8e888");
        element->SetProperty("color", enabled ? "#102119" : "#f5fbff");
    }
}

void RmlUiRuntime::SetChestContents(const std::string& markup) {
    if (document_ == nullptr) return;
    Rml::Element* container = document_->GetElementById("starter-chest-items");
    if (container == nullptr) return;
    container->SetInnerRML(markup);
    containerListeners_.clear();
    for (int slot = 0; slot < 27; ++slot) {
        const std::string elementId = "container-slot-" + std::to_string(slot);
        Rml::Element* element = document_->GetElementById(elementId);
        if (element == nullptr) continue;
        containerListeners_.push_back(
            std::make_unique<ActionListener>(callback_, elementId));
        element->AddEventListener("click", containerListeners_.back().get());
    }
}

void RmlUiRuntime::SetMinimap(const std::string& gridData, const std::string& coordinates) {
    if (document_ == nullptr || mapExpanded_ || !minimapVisible_ ||
        !overlayPanelsVisible_.empty() || gridData.size() != 32u * 32u) return;
    UpdateMinimapDisplay();
    if (gridData != lastRenderedMinimapData_) {
        std::vector<std::uint8_t> pixels(gridData.size() * 4u, 255u);
        for (std::size_t i = 0; i < gridData.size(); ++i) {
            std::array<std::uint8_t, 3> color{};
            switch (gridData[i]) {
                case '@': color = {255u, 220u, 128u}; break;
                case '?': color = {65u, 68u, 73u}; break;
                case '~': color = {44u, 105u, 166u}; break;
                case 's': color = {194u, 163u, 97u}; break;
                case '*': color = {222u, 232u, 242u}; break;
                case '#': color = {107u, 111u, 116u}; break;
                case ':': color = {126u, 91u, 61u}; break;
                case '^': color = {95u, 139u, 66u}; break;
                case ',': color = {62u, 98u, 52u}; break;
                default: color = {83u, 127u, 58u}; break;
            }
            pixels[i * 4u] = color[0];
            pixels[i * 4u + 1u] = color[1];
            pixels[i * 4u + 2u] = color[2];
        }
        renderer_.SetMinimapPixels(pixels.data(), pixels.size(), 32, 32);
        lastRenderedMinimapData_ = gridData;
    }
    if (Rml::Element* label = document_->GetElementById("minimap-coords"))
        if (coordinates != lastRenderedMinimapCoordinates_) label->SetInnerRML(coordinates);
    lastRenderedMinimapCoordinates_ = coordinates;
}

void RmlUiRuntime::SetMinimapCoordinates(const std::string& coordinates) {
    if (document_ == nullptr || mapExpanded_ || !minimapVisible_) return;
    if (Rml::Element* label = document_->GetElementById("minimap-coords"))
        if (coordinates != lastRenderedMinimapCoordinates_) label->SetInnerRML(coordinates);
    lastRenderedMinimapCoordinates_ = coordinates;
}

void RmlUiRuntime::SetMapFacing(const std::string& glyph) {
    if (document_ == nullptr || glyph.empty() || glyph == lastRenderedMapFacing_) return;
    bool updated = false;
    if (Rml::Element* compass = document_->GetElementById("minimap-north")) {
        compass->SetInnerRML(glyph);
        updated = true;
    }
    if (Rml::Element* mapFacing = document_->GetElementById("world-map-facing")) {
        mapFacing->SetInnerRML(glyph);
        updated = true;
    }
    if (updated) lastRenderedMapFacing_ = glyph;
}

void RmlUiRuntime::SetWorldMap(const std::string& gridMarkup, const std::string& coordinates) {
    if (document_ == nullptr || !mapExpanded_) return;
    if (Rml::Element* grid = document_->GetElementById("world-map-grid"))
        if (gridMarkup != lastRenderedWorldMapMarkup_) grid->SetInnerRML(gridMarkup);
    if (Rml::Element* label = document_->GetElementById("world-map-coords"))
        if (coordinates != lastRenderedWorldMapCoordinates_) label->SetInnerRML(coordinates);
    lastRenderedWorldMapMarkup_ = gridMarkup;
    lastRenderedWorldMapCoordinates_ = coordinates;
}

void RmlUiRuntime::SetWorldMapCoordinates(const std::string& coordinates) {
    if (document_ == nullptr || !mapExpanded_) return;
    if (Rml::Element* label = document_->GetElementById("world-map-coords"))
        if (coordinates != lastRenderedWorldMapCoordinates_) label->SetInnerRML(coordinates);
    lastRenderedWorldMapCoordinates_ = coordinates;
}

void RmlUiRuntime::SetMapExpanded(bool expanded) {
    mapExpanded_ = expanded;
    if (document_ == nullptr) return;
    mapExpanded_ = expanded && minimapVisible_ && overlayPanelsVisible_.empty();
    UpdateMinimapDisplay();
}

void RmlUiRuntime::ToggleMap() {
    SetMapExpanded(!mapExpanded_);
}

void RmlUiRuntime::SetChatMessage(const std::string& message) {
    if (document_ == nullptr) return;
    if (Rml::Element* element = document_->GetElementById("chat-message")) {
        element->SetInnerRML(message);
        element->SetProperty("display", message.empty() ? "none" : "block");
    }
}

void RmlUiRuntime::SetChestButtonVisible(bool visible) {
    if (document_ == nullptr) return;
    if (Rml::Element* element = document_->GetElementById("starter-chest-open"))
        element->SetProperty("display", visible ? "block" : "none");
}

void RmlUiRuntime::SetQuickbarSlot(int slot,const std::string& label,bool selected) {
    if(document_==nullptr||slot<0||slot>=9)return;
    const std::string id="slot-"+std::to_string(slot);
    if(Rml::Element* element=document_->GetElementById(id)) {
        element->SetInnerRML(label);
        element->SetProperty("border", selected ? "2dp #fff0c8" : "1dp #98a8b7bb");
        element->SetProperty("background-color", selected ? "#596f4bf2" : "#101923e8");
        element->SetProperty("border-radius", "3dp");
    }
}

void RmlUiRuntime::SetInventoryContents(const std::string& markup) {
    if (document_ == nullptr) return;
    Rml::Element* container = document_->GetElementById("inventory-items");
    if (container == nullptr) return;
    container->SetInnerRML(markup);
    inventoryListeners_.clear();
    craftingListeners_.clear();
    // Creative mode creates one native select action for each placeable block.
    for (int id = 1; id < 512; ++id) {
        const std::string elementId = "creative-select-" + std::to_string(id);
        Rml::Element* element = document_->GetElementById(elementId);
        if (element == nullptr) continue;
        const std::string action = elementId;
        inventoryListeners_.push_back(std::make_unique<ActionListener>(callback_, action));
        element->AddEventListener("click", inventoryListeners_.back().get());
    }
    for (int slot = 0; slot < 36; ++slot) {
        const std::string elementId = "inventory-slot-" + std::to_string(slot);
        Rml::Element* element = document_->GetElementById(elementId);
        if (element == nullptr) continue;
        inventoryListeners_.push_back(std::make_unique<ActionListener>(callback_, elementId));
        element->AddEventListener("click", inventoryListeners_.back().get());
    }
    for (int slot = 0; slot < 4; ++slot) {
        const std::string elementId = "gear-slot-" + std::to_string(slot);
        Rml::Element* element = document_->GetElementById(elementId);
        if (element == nullptr) continue;
        inventoryListeners_.push_back(std::make_unique<ActionListener>(callback_, elementId));
        element->AddEventListener("click", inventoryListeners_.back().get());
    }
}

void RmlUiRuntime::SetCraftingContents(const std::string& markup) {
    if (document_ == nullptr) return;
    Rml::Element* container = document_->GetElementById("crafting-recipes");
    if (container == nullptr) return;
    container->SetInnerRML(markup);
    craftingListeners_.clear();
    craftingFavoriteListeners_.clear();
    craftingTransferListeners_.clear();
    for (int index = 0; index < 128; ++index) {
        const auto attach = [this](const std::string& id,
                std::vector<std::unique_ptr<ActionListener>>& listeners) {
            Rml::Element* element = document_->GetElementById(id);
            if (element == nullptr) return;
            const std::string action = element->GetAttribute<Rml::String>("data-action", "");
            if (action.empty()) return;
            listeners.push_back(std::make_unique<ActionListener>(callback_, action));
            element->AddEventListener("click", listeners.back().get());
        };
        attach("crafting-recipe-" + std::to_string(index), craftingListeners_);
        attach("crafting-favorite-" + std::to_string(index), craftingFavoriteListeners_);
        attach("crafting-transfer-" + std::to_string(index), craftingTransferListeners_);
    }
}

std::string RmlUiRuntime::GetCraftingSearchValue() const {
    if (document_ == nullptr) return {};
    Rml::Element* element = document_->GetElementById("crafting-search");
    auto* input = dynamic_cast<Rml::ElementFormControlInput*>(element);
    if (input == nullptr) return {};
    return input->GetValue();
}

void RmlUiRuntime::SetCraftingAvailableOnly(bool enabled) {
    if (document_ == nullptr) return;
    if (Rml::Element* element = document_->GetElementById("craft-only-available"))
        element->SetClass("filter-active", enabled);
}

void RmlUiRuntime::SetCraftingFavoritesOnly(bool enabled) {
    if (document_ == nullptr) return;
    if (Rml::Element* element = document_->GetElementById("craft-favorites-only"))
        element->SetClass("filter-active", enabled);
}

void RmlUiRuntime::SetCraftingInputContents(const std::string& markup) {
    if (document_ == nullptr) return;
    if (Rml::Element* element = document_->GetElementById("crafting-input-grid"))
        element->SetInnerRML(markup);
}

void RmlUiRuntime::SetEquipmentContents(const std::string& markup) {
    if (document_ == nullptr) return;
    if (Rml::Element* element = document_->GetElementById("equipment-items"))
        element->SetInnerRML(markup);
}

void RmlUiRuntime::SetInventoryCatalogContents(const std::string& markup) {
    if (document_ == nullptr) return;
    Rml::Element* container = document_->GetElementById("inventory-catalog");
    if (container == nullptr) return;
    container->SetInnerRML(markup);
    inventoryCatalogListeners_.clear();
    inventoryFavoriteListeners_.clear();
    inventoryTransferListeners_.clear();
    for (int index = 0; index < 128; ++index) {
        const auto attach = [this](const std::string& id,
                std::vector<std::unique_ptr<ActionListener>>& listeners) {
            Rml::Element* element = document_->GetElementById(id);
            if (element == nullptr) return;
            const std::string action = element->GetAttribute<Rml::String>("data-action", "");
            if (action.empty()) return;
            listeners.push_back(std::make_unique<ActionListener>(callback_, action));
            element->AddEventListener("click", listeners.back().get());
        };
        attach("inventory-recipe-" + std::to_string(index), inventoryCatalogListeners_);
        attach("inventory-favorite-" + std::to_string(index), inventoryFavoriteListeners_);
        attach("inventory-transfer-" + std::to_string(index), inventoryTransferListeners_);
    }
}

void RmlUiRuntime::SetModResourceRoots(
        const std::vector<std::filesystem::path>& roots) {
    fileInterface_.SetAllowedRoots(roots);
    hudOverridePaths_.clear();
    for (const auto& root : roots) {
        const std::filesystem::path candidate = root / "assets" / "ui" / "hud_override.rml";
        std::error_code statusError;
        const auto status = std::filesystem::symlink_status(candidate, statusError);
        if (statusError || std::filesystem::is_symlink(status) ||
            !std::filesystem::is_regular_file(status)) continue;
        const auto bytes = std::filesystem::file_size(candidate, statusError);
        if (statusError || bytes == 0u || bytes > 512u * 1024u) continue;
        const auto canonicalRoot = std::filesystem::weakly_canonical(root, statusError);
        if (statusError) continue;
        const auto canonicalFile = std::filesystem::weakly_canonical(candidate, statusError);
        if (statusError) continue;
        const auto relative = canonicalFile.lexically_relative(canonicalRoot);
        if (relative.empty() || relative.is_absolute() || *relative.begin() == "..") continue;
        hudOverridePaths_.push_back(canonicalFile);
    }
    renderer_.SetModTextureLoader([this](const std::string& source,
            std::vector<std::uint8_t>& pixels, int& width, int& height) {
        return fileInterface_.ReadRgbaTexture(source, pixels, width, height);
    });
}

bool RmlUiRuntime::OpenModDocument(const std::filesystem::path& path) {
    if (!ready_ || context_ == nullptr || document_ == nullptr) {
        lastError_ = "Las interfaces RML de mods requieren el HUD principal activo.";
        return false;
    }
    FinalizeModDocumentClose();
    if (!fileInterface_.IsAllowedPath(path) || !fileInterface_.SetActiveRootForPath(path)) {
        lastError_ = "La interfaz del mod no pertenece a un paquete activo o su archivo no es válido.";
        return false;
    }
    document_->Hide();
    gLastRmlLogMessage.clear();
    activeModDocument_ = context_->LoadDocument(path.string());
    if (activeModDocument_ == nullptr) {
        fileInterface_.ClearActiveRoot();
        document_->Show();
        lastError_ = "No se pudo cargar la interfaz del mod.";
        if (!gLastRmlLogMessage.empty()) lastError_ += " Detalle: " + gLastRmlLogMessage;
        __android_log_print(ANDROID_LOG_ERROR, kTag, "%s", lastError_.c_str());
        return false;
    }
    Rml::Element* closeButton = activeModDocument_->GetElementById("minefade-close");
    if (closeButton == nullptr) {
        activeModDocument_->Close();
        activeModDocument_ = nullptr;
        fileInterface_.ClearActiveRoot();
        document_->Show();
        lastError_ = "La interfaz del mod debe incluir un botón con id=\"minefade-close\" para poder cerrarse.";
        return false;
    }
    modDocumentListeners_.clear();
    modDocumentListeners_.push_back(
        std::make_unique<ActionListener>(callback_, "mod-ui-close"));
    closeButton->AddEventListener("click", modDocumentListeners_.back().get());
    activeModDocument_->Show();
    lastError_.clear();
    return true;
}

void RmlUiRuntime::CloseModDocument() {
    if (activeModDocument_ == nullptr) return;
    activeModDocument_->Hide();
    modDocumentClosePending_ = true;
    if (document_ != nullptr) document_->Show();
}

void RmlUiRuntime::FinalizeModDocumentClose() {
    if (!modDocumentClosePending_ || activeModDocument_ == nullptr) return;
    activeModDocument_->Close();
    activeModDocument_ = nullptr;
    modDocumentClosePending_ = false;
    fileInterface_.ClearActiveRoot();
    modDocumentListeners_.clear();
}

void RmlUiRuntime::SetModUiDocuments(const std::vector<std::string>& labels) {
    if (document_ == nullptr) return;
    Rml::Element* list = document_->GetElementById("mod-ui-list");
    if (list == nullptr) return;
    std::string markup;
    const auto escape = [](const std::string& value) {
        std::string output;
        output.reserve(value.size());
        for (const char character : value) {
            switch (character) {
                case '&': output += "&amp;"; break;
                case '<': output += "&lt;"; break;
                case '>': output += "&gt;"; break;
                case '"': output += "&quot;"; break;
                case 39: output += "&#39;"; break;
                default: output.push_back(character); break;
            }
        }
        return output;
    };
    const std::size_t count = std::min<std::size_t>(labels.size(), 128u);
    if (count == 0u) {
        markup = "<div class=\"mod-ui-empty\">No hay interfaces RML instaladas en los mods activos.</div>";
    } else {
        for (std::size_t index = 0u; index < count; ++index) {
            markup += "<button id=\"mod-ui-open-" + std::to_string(index) + "\">" +
                      escape(labels[index]) + "</button>";
        }
    }
    // Keep listeners alive while SetInnerRML detaches the old elements.
    list->SetInnerRML(markup);
    modListListeners_.clear();
    for (std::size_t index = 0u; index < count; ++index) {
        const std::string elementId = "mod-ui-open-" + std::to_string(index);
        Rml::Element* element = document_->GetElementById(elementId);
        if (element == nullptr) continue;
        modListListeners_.push_back(std::make_unique<ActionListener>(
            callback_, "mod-ui-open:" + std::to_string(index)));
        element->AddEventListener("click", modListListeners_.back().get());
    }
}

void RmlUiRuntime::SetRenderDistanceChunks(int chunks) {
    if (document_ == nullptr) return;
    if (Rml::Element* element = document_->GetElementById("render-distance-value")) {
        const int safeChunks = std::clamp(chunks, 2, 16);
        element->SetInnerRML(std::to_string(safeChunks) + " chunks");
    }
}

void RmlUiRuntime::SetPanelVisible(const char* elementId, bool visible) {
    if (document_ == nullptr || elementId == nullptr) return;
    if (Rml::Element* element = document_->GetElementById(elementId)) {
        const std::string id(elementId);
        const bool columnPanel = id == "inventory-panel" || id == "crafting-panel";
        element->SetProperty("display", visible ? (columnPanel ? "flex" : "block") : "none");
        if (id == "pause-panel" && visible) {
            ApplyResponsiveLayout();
            if (context_ != nullptr) context_->Update();
            if (Rml::Element* resume = document_->GetElementById("resume")) {
                const Rml::Vector2f offset = resume->GetAbsoluteOffset();
                __android_log_print(ANDROID_LOG_INFO, kTag,
                    "HUD pause resume bounds: x=%.1f y=%.1f width=%.1f height=%.1f",
                    offset.x, offset.y, resume->GetClientWidth(), resume->GetClientHeight());
            }
        }

        // Never leave the live map floating above an inventory, pause, chest,
        // death or mod window. Keep this state independent of the user's map toggle.
        static constexpr const char* overlayIds[] = {
            "inventory-panel", "crafting-panel", "pause-panel", "pause-settings-panel",
            "starter-chest-panel", "death-panel", "mod-ui-panel"
        };
        const bool isOverlay = std::find_if(std::begin(overlayIds), std::end(overlayIds),
            [&id](const char* candidate) { return id == candidate; }) != std::end(overlayIds);
        if (isOverlay) {
            auto found = std::find(overlayPanelsVisible_.begin(), overlayPanelsVisible_.end(), id);
            if (visible && found == overlayPanelsVisible_.end()) {
                overlayPanelsVisible_.push_back(id);
                mapExpanded_ = false;
            }
            else if (!visible && found != overlayPanelsVisible_.end()) overlayPanelsVisible_.erase(found);
            UpdateMinimapDisplay();
        }
    }
}

} // namespace minefade
