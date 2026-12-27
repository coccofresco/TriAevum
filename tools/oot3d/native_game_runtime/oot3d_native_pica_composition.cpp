#include "oot3d_native_pica_composition.h"

#include "oot3d_typed_gameplay_bridge.h"
#include "recomp/a32_runtime.h"

#include <algorithm>
#include <array>
#include <limits>
#include <string_view>

namespace Oot3dNativeGame {
namespace {

using Scope = Oot3dNativePicaCompositionCode::Scope;

constexpr uint32_t kMeshPacketByteCountOffset = 0x10U;
// Proven ABI: oot3d_typed_actor_lifecycle.cpp reads actor r0 at destroy
// entry and actor r4 at the UpdateAll init-callback dispatch.
constexpr uint32_t kTemporalActorDestroy = 0x002D644CU;
constexpr uint32_t kTemporalActorInit = 0x004615D8U;
constexpr uint32_t kPicaCommandListCursorAddress = 0x0054CC4CU;
// Exact UI draw owners from ui_native_workflow_closure. The enclosing
// DrawViewPass also executes scene callbacks and must NOT be classified UI.
constexpr std::array kUiViews{
    Scope{kOot3dGameplayHudDrawEntry, 0x003004E0U},
    Scope{0x0041EC50U, 0x00419830U},
    // TopScreen System overlay inside the completed gameplay view; Reframed's
    // file interface drawn again there, with its overlay groups.
    Scope{0x0041EC50U, 0x0030055CU},
    Scope{0x0041F308U, 0x0030055CU},
    // Reframed's split title logo, drawn twice from its own call site.
    Scope{0x004228E4U, 0x00300520U},
    Scope{0x0041F308U, 0x0041983CU},
    Scope{0x00425930U, 0x0041EB14U},
    // Orthographic renderer-local backdrop (single model at GraphRenderer+743C).
    Scope{0x002FFF7CU, 0x00419824U},
    // Renderer orthographic deferred-model queue 6 (including Hint/Visions).
    // 0041AFAC installs its own UI projection before consuming the queue;
    // neither the shared queue executor nor its update/enqueue callers own UI.
    Scope{0x0041AFACU, 0x00419890U},
    // Screen-space overlay queue 4, consumed after DrawViewPass's UI projection.
    // Includes Hint primitives enqueued earlier by 0047087C/00483D10.
    Scope{0x004228E4U, 0x00300524U},
    // HintMovie_Init installs these two native UI dispatch callbacks in
    // GraphRenderer+7440/+7444. Only their exact invocation sites are UI.
    Scope{0x00471F60U, 0x0030051CU},
    Scope{0x00477E30U, 0x0041984CU},
    // Message renderers in DrawViewPass: backdrop/choice, auxiliary glyphs,
    // contextual message glyphs and the main message context.
    Scope{0x0042CB54U, 0x00300530U},
    Scope{0x0042A278U, 0x0030053CU},
    Scope{0x00427A3CU, 0x00300548U},
    // TopScreen 3.1 Visions list, drawn before the upper transfer 0x0041952C.
    Scope{0x0041EC50U, 0x0041952CU},
    Scope{0x00427A3CU, 0x0041952CU},
    Scope{0x0042CBCCU, 0x00300554U}};
constexpr std::array kCmbReturnPcs{
    0x002FADDCU, 0x002FADF4U, 0x002FAEC0U, 0x002FAED8U,
    0x002FEA68U, 0x002FEA74U, 0x003FE408U, 0x003FE414U,
    0x003FE430U, 0x003FE43CU,
};

constexpr std::array kPrimitivePacketReturnPcs{
    0x003FB984U, 0x003FB998U, 0x004527BCU};

constexpr std::array kAtmosphereScopes{
    Scope{kOot3dObjectKankyoDrawEntry, kOot3dActorDrawCallbackReturn},
    Scope{kOot3dSceneRendererSubmitConfiguredModelPassEntry, 0x002E2B8CU},
    Scope{kOot3dSceneRendererSubmitConfiguredModelPassEntry, 0x002E2BB8U},
    Scope{kOot3dSceneRendererSubmitConfiguredModelPassEntry, 0x0045D3E8U},
    Scope{kOot3dEnvironmentRendererUpdateGameplayFadeLayersEntry, 0x002E2BD0U},
    Scope{kOot3dEnvironmentRendererUpdateRandomizedOverlayEntry, 0x002E2BDCU},
    Scope{kOot3dGameplayDrawRandomizedTextureStageModelsEntry, 0x002E2BE8U},
    Scope{kOot3dGameplayDrawPrecipitationEffectsEntry, 0x002E2CD0U},
    Scope{kOot3dGameplayDrawCosineScaledOverlayEntry, 0x002E2D2CU},
    Scope{kOot3dGameplayDrawConfiguredProjectedOverlayEntry, 0x002E2D34U},
    Scope{kOot3dEnvironmentRendererSubmitNormalizedColor4Entry, 0x002E2D78U},
    Scope{kOot3dEnvironmentRendererSubmitNormalizedColor4Entry, 0x002E2DA4U},
    // Gameplay_Draw builds the native environment queue through the owners
    // above, then executes that queue at 0x002E2C00. The same generic executor
    // services unrelated queues elsewhere, so only this exact continuation is
    // atmospheric.
    Scope{kOot3dRendererCommandListExecuteEntry, 0x002E2C04U},
    // The only native xref to this primitive consumer is the kankyo/effect
    // render context submit at 0x003FBC58.
    Scope{kOot3dKankyoEffectPrimitiveDrawEntry, 0x003FBC5CU},
};

constexpr Oot3dNativePicaCompositionCode kEurCode{
    .CommandListCursor = kPicaCommandListCursorAddress,
    .ActorDestroy = kTemporalActorDestroy,
    .ActorInit = kTemporalActorInit,
    .ActorDraw = kOot3dActorDrawEntry,
    .ActorDrawCallbackReturn = kOot3dActorDrawCallbackReturn,
    .GameplayDraw = kOot3dGameplayDrawEntry,
    .ModelQueueSubmit = kOot3dModelQueueSubmitEntry,
    .ModelQueueSetSlot = kOot3dModelQueueSetSlotEntry,
    // Exact BL continuations in ActorShadow_SubmitFootModel,
    // ActorShadow_DrawFeet's floor-aligned helper and ActorShadow_Draw.
    .ProjectedShadowReturns = {0x001D04DCU, 0x0033E684U, 0x0033EA3CU},
    .CmbSubmitDrawHandle = kOot3dCmbRendererSubmitDrawHandleEntry,
    .CmbReturns = kCmbReturnPcs,
    // The model-array consumers 002FAD2C, 002FAE10 and 003FE374 keep the array
    // in r8 and its current index in r4 at these CMB calls. 002FEA30 uses a
    // different layout and is deliberately excluded.
    .CmbReturnsWithoutArray = {0x002FEA68U, 0x002FEA74U},
    .ModelArrayRegister = 8U,
    .MeshPacketSubmit = kOot3dMeshCommandPacketSubmitEntry,
    .PrimitivePacketBuilder = kOot3dPicaPrimitivePacketBuilderEntry,
    .PrimitivePacketReturns = kPrimitivePacketReturnPcs,
    .UiViews = kUiViews,
    .AtmosphereScopes = kAtmosphereScopes,
    .ObjectKankyoDraw = kOot3dObjectKankyoDrawEntry,
    .ConfiguredModelPass = kOot3dSceneRendererSubmitConfiguredModelPassEntry,
    .CommandListExecute = kOot3dRendererCommandListExecuteEntry,
    .Lighting = {},
};

void SetError(std::string* error, std::string_view message) {
    if (error != nullptr) {
        *error = message;
    }
}

Oot3dPicaCompositionAttribution AttributionForAtmosphere(
    uint32_t sourcePc, uint32_t nativeValue) {
    return {
        Oot3dPicaCompositionLayer::Atmosphere,
        Oot3dPicaCompositionProvenance::NativeControlFlow,
        sourcePc,
        nativeValue,
    };
}

bool Contains(std::span<const uint32_t> values, uint32_t value) {
    return std::find(values.begin(), values.end(), value) != values.end();
}

bool SameAttribution(const Oot3dPicaCompositionAttribution& left,
                     const Oot3dPicaCompositionAttribution& right) {
    return left == right;
}

} // namespace

const Oot3dNativePicaCompositionCode& Oot3dEurPicaCompositionCode() noexcept {
    return kEurCode;
}

std::vector<uint32_t> Oot3dNativePicaCompositionCode::HookPcs() const {
    std::vector<uint32_t> hooks{
        ActorDestroy, ActorInit, ActorDraw, ActorDrawCallbackReturn, GameplayDraw, ModelQueueSubmit,
        ModelQueueSetSlot, CmbSubmitDrawHandle, MeshPacketSubmit, PrimitivePacketBuilder};
    hooks.insert(hooks.end(), CmbReturns.begin(), CmbReturns.end());
    hooks.insert(hooks.end(), PrimitivePacketReturns.begin(), PrimitivePacketReturns.end());
    for (const auto scopes : {UiViews, AtmosphereScopes}) {
        for (const auto& scope : scopes) {
            hooks.push_back(scope.Entry);
            hooks.push_back(scope.Return);
        }
    }
    const auto lighting = Lighting.HookPcs();
    hooks.insert(hooks.end(), lighting.begin(), lighting.end());
    std::sort(hooks.begin(), hooks.end());
    hooks.erase(std::unique(hooks.begin(), hooks.end()), hooks.end());
    return hooks;
}

std::span<const uint32_t> Oot3dNativePicaCompositionHookPcs() noexcept {
    static const std::vector<uint32_t> hooks = kEurCode.HookPcs();
    return hooks;
}

void Oot3dNativePicaCompositionTracker::SetCode(const Oot3dNativePicaCompositionCode& code) {
    mCode = code;
    mLighting.SetCode(code.Lighting);
}

Oot3dPicaCompositionAttribution Oot3dNativePicaCompositionTracker::AttributionForCmbPass(uint8_t pass) const {
    // CmbRenderer_SubmitDrawHandle stores this byte at renderer+0x15 and uses
    // it to split MSHS meshes at the native +0x0C boundary. Native control
    // flow submits pass 0 before pass 1 throughout the model-list owners.
    return {
        pass == 0U ? Oot3dPicaCompositionLayer::OpaqueWorld
                   : Oot3dPicaCompositionLayer::TransparentWorld,
        Oot3dPicaCompositionProvenance::NativeCmbDrawPass,
        mCode.CmbSubmitDrawHandle,
        pass,
    };
}

uint32_t Oot3dNativePicaCompositionTracker::AtmosphereNativeValue(
    uint32_t sourcePc, const oot3d::recomp::a32::GuestState& state,
    oot3d::recomp::a32::MemoryBus& memory) {
    if (sourcePc == mCode.ObjectKankyoDraw) {
        uint16_t selector = std::numeric_limits<uint16_t>::max();
        if (!memory.Read16(state.r[0] + 0x1CU, &selector)) {
            ++mStats.AtmosphereSelectorReadFailures;
        }
        return selector;
    }
    if (sourcePc == mCode.ConfiguredModelPass) {
        // The sky model selector. r3 is the sky blend, which the game steps
        // every few frames as the sky colour changes: a draw parameter, not an
        // identity. Keeping it here made the same sky a new draw at each step,
        // so visual interpolation could not match it and the sky stuttered.
        return state.r[2] & 0xFFFFU;
    }
    return 0U;
}

void Oot3dNativePicaCompositionTracker::RecordUi(const ActiveAtmosphereScope& scope, uint32_t end,
                                                 uint32_t sourcePc) {
    if (scope.BeginAddressValid && end > scope.BeginAddress && !(end & 7U) && !(scope.BeginAddress & 7U) &&
        RecordPendingSpan({scope.BeginAddress, end,
                {Oot3dPicaCompositionLayer::Ui, Oot3dPicaCompositionProvenance::NativeUiLifecycle,
                 sourcePc, 0U}})) ++mStats.UiCommandSpans;
    ++mStats.UiScopeExits;
}

void Oot3dNativePicaCompositionTracker::BeginUi(uint32_t cursor) {
    if (mActiveUiScope) return;
    ActiveAtmosphereScope scope{};
    scope.BeginAddress = cursor;
    scope.BeginAddressValid = true;
    mActiveUiScope = std::move(scope);
    ++mStats.UiScopeEntries;
}

void Oot3dNativePicaCompositionTracker::EndUi(uint32_t cursor, uint32_t sourcePc) {
    // One the game itself opened, which has a return, ends there.
    if (!mActiveUiScope || mActiveUiScope->ReturnPc != 0U) return;
    const auto scope = std::move(*mActiveUiScope);
    mActiveUiScope.reset();
    RecordUi(scope, cursor, sourcePc);
}

bool Oot3dNativePicaCompositionTracker::RecordPendingSpan(
    Oot3dPicaCommandListCompositionSpan span) {
    // Reject a crossing owner before erasing nested spans. Otherwise an invalid
    // UI range could destroy valid scene attribution even though it is rejected.
    if (span.Attribution.Layer == Oot3dPicaCompositionLayer::Ui) {
        for (const auto& pending : mPendingSpans) {
            const bool overlaps = span.BeginAddress < pending.EndAddress &&
                                  pending.BeginAddress < span.EndAddress;
            const bool contains = span.BeginAddress <= pending.BeginAddress &&
                                  span.EndAddress >= pending.EndAddress;
            if (overlaps && !contains && !SameAttribution(span.Attribution, pending.Attribution)) {
                ++mStats.OverlappingPacketSpans;
                return false;
            }
        }
    }
    for (auto it = mPendingSpans.begin(); it != mPendingSpans.end();) {
        const bool overlaps = span.BeginAddress < it->EndAddress &&
                              it->BeginAddress < span.EndAddress;
        const bool adjacent = span.EndAddress == it->BeginAddress ||
                              it->EndAddress == span.BeginAddress;
        if (span.Attribution.Layer == Oot3dPicaCompositionLayer::Ui &&
            span.BeginAddress <= it->BeginAddress && span.EndAddress >= it->EndAddress) {
            // A model inside a UI view is UI, not opaque world geometry.
            it = mPendingSpans.erase(it);
            continue;
        }
        if (SameAttribution(span.Attribution, it->Attribution) &&
            span.LightBinding == it->LightBinding && (overlaps || adjacent)) {
            span.BeginAddress = std::min(span.BeginAddress, it->BeginAddress);
            span.EndAddress = std::max(span.EndAddress, it->EndAddress);
            it = mPendingSpans.erase(it);
            ++mStats.CoalescedPacketSpans;
            continue;
        }
        if (overlaps) {
            ++mStats.OverlappingPacketSpans;
            return false;
        }
        ++it;
    }
    if (mPendingSpans.size() == MaximumPendingSpans) {
        mPendingSpans.pop_front();
        ++mStats.EvictedPacketSpans;
    }
    mPendingSpans.push_back(std::move(span));
    return true;
}

void Oot3dNativePicaCompositionTracker::ObserveBlockEntry(
    uint32_t pc, const oot3d::recomp::a32::GuestState& state,
    oot3d::recomp::a32::MemoryBus& memory) {
    mLighting.ObserveBlockEntry(pc, state, memory);
    if (pc == mCode.ActorDestroy || pc == mCode.ActorInit)
        mActorLifetimes.erase(pc == mCode.ActorDestroy ? state.r[0] : state.r[4]);
    // Actor_Draw(play, actor) invokes actor+140 and resumes at its return.
    // Tag the producer's queue slots; rigid actor meshes are not static world.
    if (pc == mCode.ActorDraw) {
        uint16_t actorId = 0;
        uint64_t identity = 0;
        if (memory.Read16(state.r[1], &actorId))
            identity = (uint64_t{actorId} << 32U) | state.r[1];
        else
            ++mStats.ReadFailures;
        if (identity != 0 && !mActorLifetimes.contains(state.r[1])) {
            if (++mNextTemporalLifetime == 0) ++mNextTemporalLifetime;
            mActorLifetimes.emplace(state.r[1], mNextTemporalLifetime);
        }
        mActorDrawStack.push_back(identity);
    } else if (pc == mCode.ActorDrawCallbackReturn && !mActorDrawStack.empty()) {
        mActorDrawStack.pop_back();
    }
    if (pc == mCode.GameplayDraw) {
        mProjectedShadowRenderers.clear();
        mQueuedComposition.clear();
        mActorDrawStack.clear();
        mLighting.CaptureSceneLights(state.r[0], memory);
    } else if (pc == mCode.ModelQueueSubmit && Contains(mCode.ProjectedShadowReturns, state.r[14])) {
        // Observe after their model allocation/selection.
        // Player_DrawFeetShadow (00297E04) delegates to ActorShadow_DrawFeet
        // (001D04F4), whose floor-aligned models queue from helper 0033E450.
        // The queue consumer (002FAD2C) draws model+14/+18 CMB renderers;
        // model+10 is a resource, not a renderer or a lighting context.
        if (state.r[0] <= std::numeric_limits<uint32_t>::max() - 0x18U) {
            for (uint32_t offset : {0x14U, 0x18U}) {
                uint32_t renderer = 0;
                if (memory.Read32(state.r[0] + offset, &renderer) && renderer != 0) {
                    const auto at = std::lower_bound(
                        mProjectedShadowRenderers.begin(), mProjectedShadowRenderers.end(), renderer);
                    if (at == mProjectedShadowRenderers.end() || *at != renderer)
                        mProjectedShadowRenderers.insert(at, renderer);
                }
            }
        }
    }
    if (pc == mCode.ModelQueueSetSlot) {
        // The setter (EUR 0031487C) stores model r2 in the exact eight-byte queue slot r1.
        // Keep the producer's ownership on that slot, not on the model: the
        // same model may also be submitted by an unrelated world/UI owner.
        const auto at = std::lower_bound(mQueuedComposition.begin(), mQueuedComposition.end(), state.r[1],
            [](const QueuedComposition& entry, uint32_t address) { return entry.SlotAddress < address; });
        if ((mActiveAtmosphereScope || !mActorDrawStack.empty()) && !mActiveUiScope && state.r[2] != 0) {
            auto attribution = mActiveAtmosphereScope
                ? AttributionForAtmosphere(mActiveAtmosphereScope->SourcePc, mActiveAtmosphereScope->NativeValue)
                : Oot3dPicaCompositionAttribution{};
            attribution.NativeActorGeometry = !mActorDrawStack.empty();
            attribution.NativeActorIdentity = mActorDrawStack.empty() ? 0 : mActorDrawStack.back();
            attribution.TemporalIdentity.Lifetime = ActorTemporalLifetime(attribution.NativeActorIdentity);
            attribution.IsolatedLighting = IsTitleLogoActor(attribution.NativeActorIdentity);
            if (at != mQueuedComposition.end() && at->SlotAddress == state.r[1])
                at->Attribution = attribution;
            else
                mQueuedComposition.insert(at, {state.r[1], attribution});
        } else if (at != mQueuedComposition.end() && at->SlotAddress == state.r[1]) {
            mQueuedComposition.erase(at);
        }
        return;
    }
    const Scope called{pc, state.r[14]};
    const auto ui = std::find(mCode.UiViews.begin(), mCode.UiViews.end(), called);
    if (ui != mCode.UiViews.end() && !mActiveUiScope) {
        ActiveAtmosphereScope scope{};
        scope.SourcePc = pc;
        scope.ReturnPc = state.r[14];
        scope.BeginAddressValid = memory.Read32(mCode.CommandListCursor, &scope.BeginAddress);
        mActiveUiScope = std::move(scope);
        ++mStats.UiScopeEntries;
        return;
    }
    if (mActiveUiScope && pc == mActiveUiScope->ReturnPc) {
        const auto scope = std::move(*mActiveUiScope);
        mActiveUiScope.reset();
        uint32_t end = 0;
        if (!memory.Read32(mCode.CommandListCursor, &end)) end = 0;
        RecordUi(scope, end, scope.SourcePc);
        return;
    }
    if (std::any_of(mCode.AtmosphereScopes.begin(), mCode.AtmosphereScopes.end(),
                    [pc](const Scope& scope) { return scope.Entry == pc; })) {
        // The shared primitive writer services UI as well as environment draws.
        // Preserve the outer owner instead of relabelling its packets atmosphere.
        if (mActiveUiScope) return;
        if (mActiveAtmosphereScope.has_value()) {
            ++mStats.NestedAtmosphereScopeEntries;
            return;
        }
        if (std::find(mCode.AtmosphereScopes.begin(), mCode.AtmosphereScopes.end(), called) ==
            mCode.AtmosphereScopes.end()) {
            if (pc == mCode.CommandListExecute) {
                ++mStats.IgnoredUnrelatedCommandListExecutions;
            } else {
                ++mStats.InvalidAtmosphereReturnAddresses;
            }
            return;
        }
        ActiveAtmosphereScope scope{};
        scope.SourcePc = pc;
        scope.ReturnPc = state.r[14];
        scope.NativeValue =
            AtmosphereNativeValue(pc, state, memory);
        scope.BeginAddressValid = memory.Read32(
            mCode.CommandListCursor, &scope.BeginAddress);
        if (!scope.BeginAddressValid) {
            ++mStats.ReadFailures;
        }
        mActiveAtmosphereScope = std::move(scope);
        ++mStats.AtmosphereScopeEntries;
        return;
    }

    if (mActiveAtmosphereScope.has_value() &&
        pc == mActiveAtmosphereScope->ReturnPc) {
        auto scope = std::move(*mActiveAtmosphereScope);
        mActiveAtmosphereScope.reset();
        uint32_t endAddress = 0U;
        const bool endAddressValid =
            memory.Read32(mCode.CommandListCursor, &endAddress);
        const bool rangeValid =
            scope.BeginAddressValid && endAddressValid &&
            (scope.BeginAddress & 7U) == 0U &&
            (endAddress & 7U) == 0U && endAddress >= scope.BeginAddress;
        if (!endAddressValid) {
            ++mStats.ReadFailures;
        }
        bool directSpanRecorded = false;
        if (rangeValid && endAddress > scope.BeginAddress) {
            Oot3dPicaCommandListCompositionSpan span{
                scope.BeginAddress, endAddress,
                AttributionForAtmosphere(scope.SourcePc,
                                         scope.NativeValue)};
            if (RecordPendingSpan(std::move(span))) {
                ++mStats.DirectAtmosphereSpans;
                mStats.DirectAtmosphereBytes +=
                    endAddress - scope.BeginAddress;
                directSpanRecorded = true;
            }
        }
        if (!rangeValid) {
            ++mStats.InvalidAtmosphereCommandRanges;
        }
        if ((!rangeValid || !directSpanRecorded) &&
            !scope.PacketSpans.empty()) {
            for (auto& span : scope.PacketSpans) {
                if (RecordPendingSpan(std::move(span))) {
                    ++mStats.RecoveredAtmospherePacketSpans;
                }
            }
        }
        ++mStats.AtmosphereScopeExits;
        return;
    }

    if (mActiveCmbReturnPc.has_value() && pc == *mActiveCmbReturnPc) {
        mActiveCmbPass.reset();
        mActiveCmbReturnPc.reset();
        mActiveCmbRenderer = 0;
        ++mStats.CmbPassExits;
        return;
    }

    if (pc == mCode.CmbSubmitDrawHandle) {
        const uint32_t pass = state.r[1];
        if (pass > 1U || !Contains(mCode.CmbReturns, state.r[14])) {
            mActiveCmbPass.reset();
            mActiveCmbReturnPc.reset();
            mActiveCmbRenderer = 0;
            if (pass > 1U) {
                ++mStats.InvalidCmbPassEntries;
            } else {
                ++mStats.InvalidCmbReturnAddresses;
            }
            return;
        }
        mActiveCmbPass = static_cast<uint8_t>(pass);
        mActiveCmbReturnPc = state.r[14];
        mActiveCmbRenderer = state.r[0];
        mActiveCmbAttribution = AttributionForCmbPass(static_cast<uint8_t>(pass));
        mActiveCmbAttribution.NativeActorGeometry = !mActorDrawStack.empty() && !mActiveUiScope;
        mActiveCmbAttribution.NativeActorIdentity =
            mActiveCmbAttribution.NativeActorGeometry ? mActorDrawStack.back() : 0;
        mActiveCmbAttribution.TemporalIdentity.Lifetime =
            ActorTemporalLifetime(mActiveCmbAttribution.NativeActorIdentity);
        mActiveCmbAttribution.IsolatedLighting =
            mActiveCmbAttribution.NativeActorGeometry &&
            IsTitleLogoActor(mActiveCmbAttribution.NativeActorIdentity);
        if (!Contains(mCode.CmbReturnsWithoutArray, state.r[14])) {
            const uint64_t slot = uint64_t{state.r[mCode.ModelArrayRegister]} + uint64_t{state.r[4]} * 8U;
            const auto at = std::lower_bound(mQueuedComposition.begin(), mQueuedComposition.end(), slot,
                [](const QueuedComposition& entry, uint64_t address) { return entry.SlotAddress < address; });
            if (at != mQueuedComposition.end() && at->SlotAddress == slot) {
                if (at->Attribution.Layer != Oot3dPicaCompositionLayer::Unknown)
                    mActiveCmbAttribution = at->Attribution;
                else {
                    mActiveCmbAttribution.NativeActorGeometry = at->Attribution.NativeActorGeometry;
                    mActiveCmbAttribution.NativeActorIdentity = at->Attribution.NativeActorIdentity;
                    mActiveCmbAttribution.TemporalIdentity.Lifetime = at->Attribution.TemporalIdentity.Lifetime;
                    mActiveCmbAttribution.IsolatedLighting = at->Attribution.IsolatedLighting;
                }
            }
        }
        if (pass == 0U) {
            ++mStats.CmbOpaquePassEntries;
        } else {
            ++mStats.CmbTransparentPassEntries;
        }
        return;
    }

    if (mActivePrimitivePacket.has_value() &&
        pc == mActivePrimitivePacket->ReturnPc) {
        auto packet = std::move(*mActivePrimitivePacket);
        mActivePrimitivePacket.reset();
        uint32_t endAddress = 0U;
        const bool endAddressValid =
            packet.ContextAddress <=
                std::numeric_limits<uint32_t>::max() - 8U &&
            memory.Read32(packet.ContextAddress + 8U, &endAddress);
        if (!endAddressValid) {
            ++mStats.ReadFailures;
        }
        const bool rangeValid =
            packet.BeginAddressValid && endAddressValid &&
            (packet.BeginAddress & 7U) == 0U &&
            (endAddress & 7U) == 0U && endAddress > packet.BeginAddress;
        if (!rangeValid) {
            ++mStats.InvalidPrimitivePacketRanges;
        } else if (RecordPendingSpan(
                       {packet.BeginAddress, endAddress,
                        packet.Attribution, packet.LightBinding})) {
            ++mStats.PrimitivePacketSpans;
            mStats.PrimitivePacketBytes +=
                endAddress - packet.BeginAddress;
        }
        ++mStats.PrimitivePacketExits;
        return;
    }
    if (Contains(mCode.PrimitivePacketReturns, pc)) {
        ++mStats.UnmatchedPrimitivePacketExits;
        return;
    }
    if (pc == mCode.PrimitivePacketBuilder) {
        if (mActivePrimitivePacket.has_value()) {
            ++mStats.NestedPrimitivePacketEntries;
            return;
        }
        if (!Contains(mCode.PrimitivePacketReturns, state.r[14])) {
            ++mStats.InvalidPrimitivePacketReturnAddresses;
            return;
        }
        ActivePrimitivePacket packet{};
        packet.ReturnPc = state.r[14];
        packet.BeginAddressValid =
            memory.Read32(state.r[0], &packet.ContextAddress) &&
            packet.ContextAddress <=
                std::numeric_limits<uint32_t>::max() - 8U &&
            memory.Read32(packet.ContextAddress + 8U,
                          &packet.BeginAddress);
        if (!packet.BeginAddressValid) {
            ++mStats.ReadFailures;
        }
        if (mActiveUiScope) {
            packet.Attribution = {
                Oot3dPicaCompositionLayer::Ui,
                Oot3dPicaCompositionProvenance::NativeUiLifecycle,
                mActiveUiScope->SourcePc, 0U};
        } else if (mActiveAtmosphereScope.has_value()) {
            packet.Attribution = AttributionForAtmosphere(
                mActiveAtmosphereScope->SourcePc,
                mActiveAtmosphereScope->NativeValue);
            packet.LightBinding.WorldToView = NativeA32LightingProbe::CaptureWorldToView(memory, mCode.Lighting.Scene);
        } else if (mActiveCmbPass.has_value()) {
            packet.Attribution = mActiveCmbAttribution;
            packet.Attribution.NativeProjectedShadow = std::binary_search(
                mProjectedShadowRenderers.begin(), mProjectedShadowRenderers.end(), mActiveCmbRenderer);
            packet.LightBinding = mLighting.CaptureRenderer(mActiveCmbRenderer, memory);
        } else {
            packet.Attribution = {
                Oot3dPicaCompositionLayer::Unknown,
                Oot3dPicaCompositionProvenance::NativeControlFlow,
                mCode.PrimitivePacketBuilder,
                state.r[14],
            };
        }
        mActivePrimitivePacket = std::move(packet);
        ++mStats.PrimitivePacketEntries;
        return;
    }
    if (pc != mCode.MeshPacketSubmit) {
        return;
    }

    ++mStats.MeshPacketEntries;
    uint32_t byteCount = 0U;
    uint32_t cursor = 0U;
    if (!memory.Read32(state.r[0] + kMeshPacketByteCountOffset,
                       &byteCount) ||
        !memory.Read32(mCode.CommandListCursor, &cursor)) {
        ++mStats.ReadFailures;
        return;
    }
    const int32_t signedByteCount = static_cast<int32_t>(byteCount);
    if (signedByteCount <= 0) {
        return;
    }
    const uint64_t end = static_cast<uint64_t>(cursor) + byteCount;
    if ((cursor & 7U) != 0U || (byteCount & 7U) != 0U ||
        end > std::numeric_limits<uint32_t>::max()) {
        ++mStats.InvalidPacketSpans;
        return;
    }
    if (!mActiveAtmosphereScope.has_value() &&
        !mActiveCmbPass.has_value()) {
        ++mStats.UnattributedPacketSpans;
        return;
    }

    Oot3dPicaCommandListCompositionSpan span{
        cursor, static_cast<uint32_t>(end), {}};
    if (mActiveAtmosphereScope.has_value()) {
        span.Attribution = AttributionForAtmosphere(
            mActiveAtmosphereScope->SourcePc,
            mActiveAtmosphereScope->NativeValue);
        span.LightBinding.WorldToView = NativeA32LightingProbe::CaptureWorldToView(memory, mCode.Lighting.Scene);
        ++mStats.AtmospherePacketSpans;
        ++mStats.RecordedPacketSpans;
        mActiveAtmosphereScope->PacketSpans.push_back(std::move(span));
        return;
    } else {
        span.Attribution = mActiveCmbAttribution;
        // 0030F4D0 r0 is a CMB renderer INSTANCE, while 00466E2C r0 is
        // its mesh command-packet descriptor. The descriptor selects two
        // alternating backing command buffers; neither the active buffer nor
        // the destination cursor is an instance identity. The frontend adds
        // the trigger's offset inside this packet, distinguishing its draws.
        if (!mActiveUiScope && mActiveCmbRenderer != 0 && state.r[0] != 0 &&
            (!span.Attribution.NativeActorGeometry || span.Attribution.NativeActorIdentity != 0)) {
            span.Attribution.TemporalIdentity = {
                span.Attribution.NativeActorIdentity, mActiveCmbRenderer, state.r[0],
                uint64_t{*mActiveCmbPass} << 32U,
                span.Attribution.NativeActorGeometry ? span.Attribution.TemporalIdentity.Lifetime
                                                     : mWorldTemporalLifetime};
            span.Attribution.TemporalPacketBeginAddress = cursor;
        }
        span.Attribution.NativeProjectedShadow = std::binary_search(
            mProjectedShadowRenderers.begin(), mProjectedShadowRenderers.end(), mActiveCmbRenderer);
        if (!mActiveUiScope) {
            span.LightBinding = mLighting.CaptureRenderer(mActiveCmbRenderer, memory);
        }
    }
    if (RecordPendingSpan(std::move(span))) {
        ++mStats.RecordedPacketSpans;
    }
}

bool Oot3dNativePicaCompositionTracker::TakeCommandListCompositionSpans(
    uint32_t commandListAddress, uint32_t commandListSize,
    std::vector<Oot3dPicaCommandListCompositionSpan>& spans,
    std::string* error) {
    spans.clear();
    const uint64_t end64 =
        static_cast<uint64_t>(commandListAddress) + commandListSize;
    if ((commandListAddress & 3U) != 0U ||
        (commandListSize & 3U) != 0U ||
        end64 > std::numeric_limits<uint32_t>::max()) {
        SetError(error, "submitted command-list range is invalid");
        return false;
    }
    const uint32_t commandListEnd = static_cast<uint32_t>(end64);
    for (auto it = mPendingSpans.begin(); it != mPendingSpans.end();) {
        const bool intersects = it->BeginAddress < commandListEnd &&
                                commandListAddress < it->EndAddress;
        if (!intersects) {
            ++it;
            continue;
        }
        const bool contained = it->BeginAddress >= commandListAddress &&
                               it->EndAddress <= commandListEnd;
        if (contained) {
            spans.push_back(*it);
            ++mStats.ConsumedPacketSpans;
        } else {
            ++mStats.PartiallyOverlappingSubmissions;
        }
        it = mPendingSpans.erase(it);
    }
    std::sort(spans.begin(), spans.end(),
              [](const auto& left, const auto& right) {
                  return left.BeginAddress < right.BeginAddress;
              });
    return true;
}

void Oot3dNativePicaCompositionTracker::Reset() noexcept {
    if (++mNextTemporalLifetime == 0) ++mNextTemporalLifetime;
    mWorldTemporalLifetime = mNextTemporalLifetime;
    mActorLifetimes.clear();
    mActiveUiScope.reset();
    mActiveCmbPass.reset();
    mActiveCmbReturnPc.reset();
    mActiveCmbRenderer = 0;
    mProjectedShadowRenderers.clear();
    mQueuedComposition.clear();
    mActorDrawStack.clear();
    mActiveCmbAttribution = {};
    mLighting.Reset();
    mActiveAtmosphereScope.reset();
    mActivePrimitivePacket.reset();
    mPendingSpans.clear();
    mStats = {};
}

const Oot3dNativePicaCompositionStats&
Oot3dNativePicaCompositionTracker::Stats() const noexcept {
    return mStats;
}

} // namespace Oot3dNativeGame
