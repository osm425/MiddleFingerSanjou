#include "GameState.h"
#include <random>

namespace {
// 단일 프레임에서 조정할 관절, 몸통, 이동, 검과 망토 상태를 모은다.
struct SkillActionPose {
	float armLift = 0.0f;
	float armReach = 0.0f;
	float elbowBend = 0.0f;
	float armYaw = 0.0f;
	float torsoRotationX = 0.0f;
	float torsoRotationY = 0.0f;
	float torsoRotationZ = 0.0f;
	float leftLegPitch = 0.0f;
	float rightLegPitch = 0.0f;
	float leftKneeFlex = 0.0f;
	float rightKneeFlex = 0.0f;
	float rootY = 0.0f;
	float forward = 0.0f;
	glm::vec3 heldSwordDirection{ 0.0f };
	float heldSwordRotationY = 0.0f;
	float capeRotationX = 0.0f;
};

// 자세 유지 시간과 프레임 진입 시 재생할 음성·효과음 정보를 저장한다.
struct SkillFrame {
	SkillActionPose pose;
	double duration;
	const wchar_t* voiceOnEnter = nullptr;
	unsigned voiceCueBit = 0;
	bool swordThrowOnEnter = false;
	bool swordRetrievalOnEnter = false;
	std::vector<const wchar_t*> soundEffectsOnEnter;
	std::vector<const wchar_t*> stage1SoundEffectsOnEnter;
	double unsealedSoundEffectDelay = 0.0;
	std::vector<const wchar_t*> stage2SoundEffectsOnEnter;
	const wchar_t* stage1VoiceOnEnter = nullptr;
	const wchar_t* stage2VoiceOnEnter = nullptr;
};

constexpr float unsealedSwordForwardSpeed = 20.0f;
constexpr float unsealedSwordFlightDistance = 20.0f;
constexpr float thrownSwordGravity = 9.8f;
constexpr float enemyMinimumAttackDistance = 1.5f;
constexpr float enemyActionKnockbackDistance = 0.75f;
constexpr float autoTargetCharacterStepPerFrame = CHARACTER_MOVE_SPEED / 60.0f;
constexpr float enemyKnockbackStepPerFrame = 5.0f / 60.0f;

// 읽기 쉬운 인자 목록으로 애니메이션 한 프레임의 자세 값을 만든다.
SkillActionPose action(float armLift = 0.0f, float armReach = 0.0f, float elbowBend = 0.0f,
	float leftLegPitch = 0.0f, float rightLegPitch = 0.0f, float leftKneeFlex = 0.0f,
	float rightKneeFlex = 0.0f, float rootY = 0.0f, float forward = 0.0f,
	float armYaw = 0.0f, float torsoRotationX = 0.0f,
	float torsoRotationY = 0.0f, float torsoRotationZ = 0.0f,
	float heldSwordRotationY = 0.0f,
	glm::vec3 heldSwordDirection = glm::vec3(0.0f),
	float capeRotationX = 0.0f
	) {
	return { armLift, armReach, elbowBend, armYaw, torsoRotationX, torsoRotationY, torsoRotationZ,
		leftLegPitch, rightLegPitch, leftKneeFlex, rightKneeFlex, rootY, forward,
		heldSwordDirection, heldSwordRotationY, capeRotationX };
}

// Shared leg poses keep the repeated kick sequences consistent across skills.
// 오른다리 킥 시퀀스에서 공유하는 기준 자세를 정의한다.
const SkillActionPose& rightLegRaisedToFace() {
	static const SkillActionPose pose = action(0.2f, 0.0f, -1.0f, 0.0f, 2.50f, 0.0f, -1.00f, 0.0f, 0.0f, 0.0f, -0.1f, 0.2f);
	return pose;
}

const SkillActionPose& rightLegStompAndLeftKneel() {
	static const SkillActionPose pose = action(0.2f, 0.0f, -1.0f, 0.20f, 1.20f, -1.20f, -1.20f, -0.6f, 0.0f, 0.0f, 0.18f,0.2f,0.0f,0.0f,glm::vec3(0.0f,0.0f,0.0f),0.5f);
	return pose;
}

const SkillActionPose& rightLegTuckedFootDown() {
	static const SkillActionPose pose = action(0.2f, 0.0f, -1.0f, 0.0f, 1.40f, 0.0f, -1.40f);
	return pose;
}

const SkillActionPose& rightLegExtendedKick() {
	static const SkillActionPose pose = action(0.2f, 0.0f, -1.0f, -0.08f, 2.22f, -0.55f, 0.0f, 0.0f, 0.0f, 0.0f, -0.06f,0.3f,-0.5f,0.0f,glm::vec3(0.0f,0.0f,0.0f), 1.0f);
	return pose;
}

const SkillActionPose& rightLegHorizontal() {
	static const SkillActionPose pose = action(0.2f, 0.0f, -1.0f, 0.12f, 1.57f, -0.80f, 0.0f, 0.0f, 0.0f, 0.0f, -0.03f,0.3f,-0.2f,0.0f,glm::vec3(0.0f,0.0f,0.0f), 1.2f);
	return pose;
}

// 검을 뽑아 올리고 내려베기·가로베기·올려베기를 잇는 7개 자세를 반환한다.
const std::array<SkillActionPose, 7>& swordComboPoses() {
	static const std::array<SkillActionPose, 7> poses = { {
		action(2.0f, -0.8f, 1.5f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, -0.04f,0.0f,0.0f), // bend the arm back so the hand reaches the sword grip on the back
		action(0.0f, -3.60f, 0.0f, -0.6f, 0.72f, -0.1f, -0.72f, -0.3f, 0.0f, 0.0f, -0.1f,0.0f,0.0f,0.0f,glm::vec3(0.0f,0.0f,0.0f),0.3f), // extend the sword arm upward with a slight -X sweep
		action(0.8f, 0.0f, 0.0f, -0.9f, 1.5f, -0.3f, -1.6f, -0.8f, 0.0f, -1.50f, 0.6f,0.0f,0.0f, -1.12f,glm::vec3(0.0f,1.0f,1.0f),1.0f), // swing the sword down in front
		action(2.76f, 1.6f, 1.57f, -0.9f, 1.5f, -0.3f, -1.6f, -0.8f, 0.0f, 0.0f, 0.3f,0.0f,0.0f,-1.12f,glm::vec3(0.0f,0.0f,0.0f),0.3f), // raise the elbow and bend the forearm 90 degrees to the character's right
		action(0.5f, 0.0f, 0.0f, -0.7f, 0.7f, 0.0f, 0.0f, -0.3f, 0.0f, 1.0f, -0.05f,0.5f,0.0f,-1.8f,glm::vec3(0.0f,0.0f,0.0f),1.0f), // swing horizontally to the right
		action(-0.22f, 1.25f, 0.0f, -0.9f, 1.5f, -0.3f, -1.6f, -0.8f, 0.05f, -0.22f, 0.32f,0.0f,0.0f,0.0f,glm::vec3(0.0f,0.0f,0.0f),1.0f), // extend the sword arm backward
		action(2.72f, 0.85f, 0.0f, 1.12f, -0.9f, -0.72f, -0.3f, -0.5f, 0.5f, -1.0f, -0.2f,-0.4f,0.0f,1.8f,glm::vec3(0.0f,0.0f,0.0f),0.6f) // swing forward and upward
	}};
	return poses;
}

// 봉인된 검 단계 6개 스킬의 자세·시간·보이스·효과음 프레임을 만든다.
const std::array<std::vector<SkillFrame>, 6>& sealedSkillFrames() {
	static const auto& combo = swordComboPoses();
	static const std::array<std::vector<SkillFrame>, 6> frames = {{
		{ // 1. Lift, stomp and kneel, tuck, then kick high
			{ rightLegRaisedToFace(), 0.5 },
			{ rightLegStompAndLeftKneel(), 0.5, L"9SV-BAT3-BR1-1.wav", 0x1u, false, false, { L"middlefather_0_1.wav" }, { L"middlefather_0_1.wav" } },
			{ rightLegTuckedFootDown(), 0.5, L"human_jump.wav", 0x1u, false, false,{ L"human_jump.wav" },{ L"human_jump.wav" } },
			{ rightLegExtendedKick(), 1.0, L"9SV-BAT3-BR1-2.wav", 0x2u, false, false, { L"middlefather_1_1.wav" }, { L"middlefather_1_1.wav" } }
		},
		{ // 2. Seven-part sword combo
			{ combo[0], 0.05 },
			{ combo[1], 0.6, nullptr, 0, false, false, { L"middlefather_0_7-1.wav" }, { L"middlefather_0_7-1.wav", L"middlefather_f_1-1.wav" } },
			{ combo[2], 0.6, L"9SV-BAT3-BR4-1.wav", 0x1u, false, false, { L"middlefather_0_7-2.wav" }, { L"middlefather_0_7-2.wav", L"middlefather_f_1.wav" } },
			{ combo[3], 0.6, nullptr, 0, false, false, {}, { L"middlefather_ch_1.wav" } },
			{ combo[4], 0.6, L"9SV-BAT3-BR4-2.wav", 0x2u, false, false, { L"middlefather_0_8.wav" }, { L"middlefather_0_8.wav", L"middlefather_f_1.wav" } },
			{ combo[5], 1.2, nullptr, 0, false, false, { L"middlefather_0_9-1.wav" }, { L"middlefather_0_9-1.wav", L"middlefather_f_1.wav" } },
			{ combo[6], 1.0, L"9SV-BAT3-BR4-3.wav", 0x4u, false, false, { L"middlefather_0_9-2.wav" }, { L"middlefather_0_9-2.wav", L"middlefather_f_1-1.wav" } }
		},
		{ // 3. Repeated kicks, jump, and landing
			{ rightLegTuckedFootDown(), 0.1 },
			{ rightLegExtendedKick(), 0.2, L"9SV-BAT3-BR2-1.wav", 0x1u, false, false, { L"middlefather_1_1.wav" }, { L"middlefather_1_1.wav" } },
			{ rightLegTuckedFootDown(), 0.1 },
			{ rightLegHorizontal(), 0.6, nullptr, 0, false, false, { L"middlefather_2_3.wav" }, { L"middlefather_2_3.wav" } },
			{ rightLegStompAndLeftKneel(), 0.2, L"bored_to_play_2.wav", 0x2u, false, false, { L"human_jump.wav" }, { L"human_jump.wav" } },
			{ action(1.0f, 1.0f, 1.2f, -0.35f, 1.48f, -0.85f, 0.0f, 3.0f, 0.0f, 0.0f, -0.05f,0.4f,0.0f,0.0f,glm::vec3(0.0f,0.0f,0.0f),1.2f), 0.8, nullptr, 0, false, false, { L"middlefather_0_3.wav" }, { L"middlefather_0_3.wav" } },
			{ action(1.0f, 1.0f, 1.2f, -0.30f, 2.08f, -0.55f, -0.6f, 3.0f, 0.0f, 0.0f, -0.03f,0.4f,0.0f,0.0f,glm::vec3(0.0f,0.0f,0.0f),1.2f), 0.1, nullptr, 0, false, false, { L"human_jump.wav" }, { L"human_jump.wav" } },
			{ rightLegStompAndLeftKneel(), 1.0 , L"bored_to_play_3.wav", 0x4u, false, false, { L"middlefather_0_1.wav" }, { L"middlefather_0_1.wav" } }
		},
		{ // 4. Reuse tuck / kick / tuck / horizontal kick poses
			{ rightLegTuckedFootDown(), 0.1 },
			{ rightLegExtendedKick(), 0.2, nullptr, 0, false, false, { L"middlefather_1_1.wav" }, { L"middlefather_1_1.wav" } },
			{ rightLegTuckedFootDown(), 0.1 },
			{ rightLegHorizontal(), 0.5, L"9SV-BAT3-BR2-2.wav", 0x2u, false, false, { L"middlefather_2_3.wav" }, { L"middlefather_2_3.wav" } }
		},
		{ // 5. Reuse the stomp setup, then dash with a horizontal kick
			{ rightLegRaisedToFace(), 0.5 },
			{ rightLegStompAndLeftKneel(), 0.5, nullptr, 0, false, false, { L"middlefather_0_1.wav" }, { L"middlefather_0_1.wav" } },
			{ rightLegTuckedFootDown(), 0.5 },
			{ rightLegHorizontal(), 1.0, nullptr, 0, false, false, { L"middlefather_2_3.wav" }, { L"middlefather_2_3.wav" } }
		},
		{ // 6. Reuse the sword combo, then transition and throw at the 3_10 pose
			{ combo[0], 0.05 },
			{ combo[1], 0.6, nullptr, 0, false, false, { L"middlefather_0_7-1.wav" }, { L"middlefather_0_7-1.wav", L"middlefather_f_1-1.wav" }, 0.0, { L"middlefather_0_7-1.wav", L"middlefather_ch_1.wav" } },
			{ combo[2], 0.6, nullptr, 0, false, false, { L"middlefather_0_7-2.wav" }, { L"middlefather_0_7-2.wav", L"middlefather_f_1.wav" }, 0.0, { L"middlefather_0_7-2.wav", L"middlefather_f_1-1.wav" } },
			{ combo[3], 0.6, nullptr, 0, false, false, {}, { L"middlefather_ch_1.wav" }, 0.0, { L"middlefather_ch_1.wav" } },
			{ combo[4], 0.6, nullptr, 0, false, false, { L"middlefather_0_8.wav" }, { L"middlefather_0_8.wav", L"middlefather_f_1.wav" }, 0.0, { L"middlefather_0_8.wav", L"middlefather_f_1.wav" } },
			{ combo[5], 1.2, nullptr, 0, false, false, { L"middlefather_0_9-1.wav" }, { L"middlefather_0_9-1.wav", L"middlefather_ch_1.wav" }, 0.0, { L"middlefather_0_9-1.wav", L"middlefather_ch_1.wav" } },
			// Stage-1 skill 6 uses the longer skill-2 combo pose timing for this final swing.
			{ combo[6], 1.5, nullptr, 0x8u, false, false, { L"middlefather_0_9-2.wav" }, { L"middlefather_0_9-2.wav", L"middlefather_f_1-1.wav" }, 0.0, { L"middlefather_0_9-2.wav", L"middlefather_f_1-2.wav" },
				L"9SV-BAT3-BR2-2-05.wav", L"9SV-BAT3-BR2-2-05.wav" },
			{ action(0.36f, 0.2f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f) , 1.0, nullptr, 0, true, false, { L"middlefather_rl_1.wav" } }
		}
	}};
	return frames;
}

// 레바테인 스킬에서 재사용할 준비·킥·베기·찌르기 자세를 정의한다.
const SkillActionPose& laevateinnReadyPose() {
	static const SkillActionPose pose = action(0.0f, -0.0f, 0.0f, 0.20f, 1.20f, -1.20f, -1.20f, -0.6f, 0.0f, 0.0f, 0.18f, 0.2f,0.0f, 1.12f,glm::vec3(0.0f,0.0f,1.0f),0.4f);
	return pose;
}

const SkillActionPose& laevateinnSlashReadyPose() {
	static const SkillActionPose pose = action(2.48f,-0.5f,0.2f,-0.6f,0.8f,0.0f,0.0f,0.0f,0.0f, 0.0f,0.0f,0.0f,0.0f, -1.12f,glm::vec3(0.0f,0.0f,-1.0f),0.6f);
	return pose;
}

const SkillActionPose& laevateinnHighKickPose() {
	static const SkillActionPose pose = action(0.18f, 0.58f, 0.0f, -0.08f, 2.22f,
		-0.55f, 0.0f, 0.0f, 0.0f, 0.16f, -0.06f, 0.3f, -0.5f, 1.12f,glm::vec3(0.0f,-0.5f,1.0f),1.0f);
	return pose;
}

const SkillActionPose& laevateinnVerticalKickPose() {
	static const SkillActionPose pose = action(0.24f, 0.54f, 0.0f, 0.12f, 1.57f, -0.80f, 0.0f, 0.0f, 0.0f, 0.12f, -0.03f, 0.3f, -0.2f, 1.12f, glm::vec3(0.0f, -0.5f, 1.0f),1.2f);
	return pose;
}
//---
const SkillActionPose& laevateinnHorizontalSlashPose() {
	static const SkillActionPose pose = action(0.0f, 1.0f, 0.1f, -0.6f, 0.72f, -0.1f, -0.72f, -0.2f, 0.0f, -0.88f, 0.18f, 0.4f, 0.0f, 1.12f, glm::vec3(0.0f,0.0f,1.0f),0.2f);
	return pose;
}

const SkillActionPose& laevateinnStabPose() {
	static const SkillActionPose pose = action(0.5f,0.0f,0.0f, -0.6f, 0.72f, -0.1f, -0.72f, -0.2f, 0.12f, -1.0f, 0.10f,-0.4f, 0.0f, 1.12f, glm::vec3(0.0f, 0.0f, 1.0f),0.2f);
	return pose;
}

const SkillActionPose& laevateinnsuperslashPose() {
	static const SkillActionPose pose = action(2.72f, 0.85f, 0.0f, 1.12f, -0.9f, -0.72f, -0.3f, -0.5f, 0.5f, -1.0f, -0.2f, -0.4f, 0.0f, 0.0f, glm::vec3(-1.0f, 0.0f, -1.0f),0.6f);
	return pose;
}

const SkillActionPose& laevateinnSkill6SlashPose() {
	static const SkillActionPose pose = action(1.0f, 0.0f, 0.0f, -0.6f, 0.72f, -0.1f, -0.72f, -0.2f, -0.30f, 1.4f, -0.05f, 0.5f,0.0f, 0.0f, glm::vec3(0.0f, 0.0f, 0.0f),1.0f);
	return pose;
}

// 레바테인 단계 스킬의 동작 순서와 프레임별 대사·효과음을 구성한다.
const std::array<std::vector<SkillFrame>, 6>& laevateinnSkillFrames() {
	static const auto& combo = swordComboPoses();
	static const std::array<std::vector<SkillFrame>, 6> frames = [] {
		std::array<std::vector<SkillFrame>, 6> result{};
		result[0] = { // 1. Lower, high kick, raise the sword, dash and cut down.
			{ laevateinnReadyPose(), 0.2, nullptr, 0, false, false, { L"human_drag.wav" } },
			{ laevateinnHighKickPose(), 1.0, L"9SV-BAT3-BR6-1.wav", 0x1u, false, false, { L"middlefather_1_1.wav" } },
			{ laevateinnSlashReadyPose(), 0.4, nullptr, 0, false, false, { L"middlefather_1_2-1.wav", L"middlefather_f_1-2.wav" } },
			{ combo[2], 0.75, L"9SV-BAT3-BR6-2-01.wav", 0x2u, false, false, { L"middlefather_1_2-2.wav", L"middlefather_f_1-1.wav" } }
		};
		result[1] = { // 2. Two high kicks, one vertical kick, then two three-stab batches and retreat.
			{ laevateinnReadyPose(), 0.1 },
			{ laevateinnHighKickPose(), 0.1, L"9SV-BAT3-BR7-1.wav", 0x8u, false, false, { L"middlefather_1_1.wav" } },
			{ laevateinnReadyPose(), 0.1 },
			{ laevateinnHighKickPose(), 0.1, nullptr, 0, false, false, { L"middlefather_1_1.wav" } },
			{ laevateinnReadyPose(), 0.1 },
			{ laevateinnVerticalKickPose(), 0.5, nullptr, 0, false, false, { L"middlefather_2_3.wav" } },

		};
		result[1].push_back({ laevateinnHorizontalSlashPose(), 0.1 });
		result[1].push_back({ laevateinnStabPose(), 0.6, L"is_hot_1.wav", 0x2u, false, false, { L"middlefather_ch_1.wav" } });
		for (int batch = 0; batch < 2; ++batch) {
			for (int stab = 0; stab < 3; ++stab) {
				if (stab == 0) {
					const wchar_t* batchCue = batch == 0 ? L"middlefather_f_1-1.wav" : L"middlefather_f_1-2.wav";
					result[1].push_back({ laevateinnHorizontalSlashPose(), 0.1, nullptr, 0, false, false, { batchCue } });
				}
				else {
					result[1].push_back({ laevateinnHorizontalSlashPose(), 0.1 });
				}
				result[1].push_back({ laevateinnStabPose(), 0.1, nullptr, 0, false, false, { L"middlefather_2_4.wav" } });
			}
			result[1].push_back({ laevateinnStabPose(), 0.35 });
		}
		result[1].push_back({ laevateinnStabPose(), 0.5, L"is_hot_2.wav", 0x4u, false, false,
			{ L"middlefather_ch_1.wav", L"middlefather_2_5-1.wav" } });
		result[1].push_back({ laevateinnSkill6SlashPose(), 1.5, nullptr, 0, false, false,
			{ L"middlefather_2_5-2.wav", L"middlefather_f_1-1.wav" } }); // withdraw with the sword



		result[2] = { // 3. Down, right-to-left, up, heavy down, throw, leap-kick and retrieve.
			{ laevateinnSlashReadyPose(), 0.2, nullptr, 0, false, false, { L"middlefather_ch_1.wav" } },
			{ combo[2], 0.5, L"9SV-BAT3-BR8-1.wav", 0x4u, false, false, { L"middlefather_f_1-1.wav" } },
			{ combo[3], 0.2, nullptr, 0, false, false, { L"middlefather_ch_1.wav" } },
			{ combo[4], 0.6, L"9SV-BAT3-BR8-2.wav", 0x8u, false, false, { L"middlefather_f_1.wav" } },
			{ combo[6], 0.5, L"9SV-BAT3-BR8-3-01.wav", 0x10u, false, false, { L"middlefather_f_1-2.wav" } },
			{ laevateinnsuperslashPose(), 0.5, nullptr, 0, false, false, { L"middlefather_ch_1.wav" } },
			{ combo[6],0,nullptr,0,false,false },
			{ combo[4], 0.8, L"9SV-BAT3-BR1-2-06.wav", 0x20u, false, false, { L"middlefather_6_4.wav", L"middlefather_f_1.wav" } },
			{ laevateinnsuperslashPose(), 0.5, nullptr, 0, false, false, { L"middlefather_f_1-1.wav" } },
			{ combo[4], 0.5, L"9SV-BAT3-BR6-2-02.wav", 0x40u, true, false, { L"middlefather_5_1-2.wav" } }, // throw at this frame's start
			{ rightLegStompAndLeftKneel(), 0.5, nullptr, 0, false, false, { L"human_drag.wav" } },
			{ action(1.0f, 1.0f, 1.2f, 0.2f, 1.48f, -1.5f, 0.0f, 1.0f, 0.0f, 0.0f, -0.05f, 0.6f,0.0f, 0.0f, glm::vec3(0.0f, 0.0f, 0.0f),1.2f), 1.2, nullptr, 0, false, false, { L"human_jump.wav" } },
			{ action(1.0f, 1.0f, 1.2f, 0.2f, 1.95f, -1.5f, -0.75f, 1.0f, 0.1f, 0.12f, 0.18f,0.6f,0.0f, 0.0f, glm::vec3(0.0f, 0.0f, 0.0f),1.2f), 1.8,
				L"bulls_eye_1.wav", 0x2u, false, false, { L"middlefather_ch_1.wav" } },
			{ action(2.72f, 0.85f, 0.0f, 0.0f, -0.3f, 0.0f, -1.2f, 0.0f, 0.0f, -1.0f,0.1f,-0.4f,0.0f, 0.0f, glm::vec3(-1.0f, 0.0f, -1.0f),0.3f), 1.5, L"9SV-BAT3-BR4-3-02.wav", 0x80u, false, true,
				{ L"middlefather_5_2-2.wav" } }
		};
		result[4] = { // 5. Downward strike, then a dashing horizontal cut.
			{ laevateinnSlashReadyPose(), 0.12, nullptr, 0, false, false, { L"middlefather_ch_1.wav" } },
			{ combo[2], 0.5, L"come_on_2.wav", 0x2u, false, false, { L"middlefather_1_2-2.wav", L"middlefather_f_1-2.wav" } },
			{ combo[3], 0.5 },
			{ combo[4], 0.6, nullptr, 0, false, false, { L"middlefather_2_5-2.wav", L"middlefather_f_1-1.wav" } }
		};
		return result;
	}();
	return frames;
}

// 관절 좌표를 X·Y·Z축으로 돌리고 두 자세 사이를 보간한다.
glm::vec3 rotateX(const glm::vec3& vector, float angle) {
	const float c = std::cos(angle), s = std::sin(angle);
	return { vector.x, vector.y * c - vector.z * s, vector.y * s + vector.z * c };
}

glm::vec3 rotateZ(const glm::vec3& vector, float angle) {
	const float c = std::cos(angle), s = std::sin(angle);
	return { vector.x * c - vector.y * s, vector.x * s + vector.y * c, vector.z };
}

glm::vec3 rotateY(const glm::vec3& vector, float angle) {
	const float c = std::cos(angle), s = std::sin(angle);
	return { vector.x * c + vector.z * s, vector.y, -vector.x * s + vector.z * c };
}

SkillActionPose mixPose(const SkillActionPose& a, const SkillActionPose& b, float t) {
	return {
		a.armLift + (b.armLift - a.armLift) * t,
		a.armReach + (b.armReach - a.armReach) * t,
		a.elbowBend + (b.elbowBend - a.elbowBend) * t,
		a.armYaw + (b.armYaw - a.armYaw) * t,
		a.torsoRotationX + (b.torsoRotationX - a.torsoRotationX) * t,
		a.torsoRotationY + (b.torsoRotationY - a.torsoRotationY) * t,
		a.torsoRotationZ + (b.torsoRotationZ - a.torsoRotationZ) * t,
		a.leftLegPitch + (b.leftLegPitch - a.leftLegPitch) * t,
		a.rightLegPitch + (b.rightLegPitch - a.rightLegPitch) * t,
		a.leftKneeFlex + (b.leftKneeFlex - a.leftKneeFlex) * t,
		a.rightKneeFlex + (b.rightKneeFlex - a.rightKneeFlex) * t,
		a.rootY + (b.rootY - a.rootY) * t,
		a.forward + (b.forward - a.forward) * t,
		a.heldSwordDirection + (b.heldSwordDirection - a.heldSwordDirection) * t,
		a.heldSwordRotationY + (b.heldSwordRotationY - a.heldSwordRotationY) * t,
		a.capeRotationX + (b.capeRotationX - a.capeRotationX) * t
	};
}

// 프레임 목록의 전체 재생 시간을 누적해 반환한다.
double frameSequenceDuration(const std::vector<SkillFrame>& frames) {
	double total = 0.0;
	for (const SkillFrame& frame : frames) total += frame.duration;
	return total;
}

// 지정 프레임이 동작 목록에서 시작하는 누적 시각을 계산한다.
double frameStartTime(const std::vector<SkillFrame>& frames, size_t frameIndex) {
	double start = 0.0;
	for (size_t i = 0; i < frameIndex && i < frames.size(); ++i) start += frames[i].duration;
	return start;
}

// 프레임 목록에서 지정된 이벤트 플래그가 켜진 시각을 계산한다.
double frameEventTime(const std::vector<SkillFrame>& frames, bool SkillFrame::*eventFlag) {
	double elapsed = 0.0;
	for (const SkillFrame& frame : frames) {
		if (frame.*eventFlag) return elapsed;
		elapsed += frame.duration;
	}
	return elapsed;
}

// 봉인된 검 6번의 마지막 모션 진입 시각을 검 투척 시각으로 사용한다.
double sealedSkill6ThrowTime() {
	return frameEventTime(sealedSkillFrames()[5], &SkillFrame::swordThrowOnEnter);
}

// 레바테인 3번에서 검을 던지거나 회수하는 프레임 시각을 찾는다.
double laevateinnSkill3FrameEventTime(bool SkillFrame::*eventFlag) {
	return frameEventTime(laevateinnSkillFrames()[2], eventFlag);
}

constexpr double swordPullbackTransitionSeconds = 0.35;
constexpr double swordPreThrowHoldSeconds = 1.8;
constexpr double swordReleasePoseTransitionSeconds = 0.25;
constexpr double unsealedSwordRecoverySeconds = 0.35;
constexpr double laevateinnSkill6HoldBeforeSlash = 2.0;
constexpr double laevateinnSkill6PostSlashWait = 5.0;
constexpr float laevateinnSkill3SwordTargetBackOffset = 0.45f;

// 봉인 해제 6번 스킬의 준비·손잡이 이동·던지기 전환 시각을 계산한다.
double unsealedSwordPullbackStart() {
	return frameSequenceDuration(sealedSkillFrames()[1]);
}

double unsealedSwordPullbackEnd() {
	return unsealedSwordPullbackStart() + swordPullbackTransitionSeconds;
}

double unsealedSwordReleasePoseStart() {
	return unsealedSwordPullbackEnd() + swordPreThrowHoldSeconds;
}

double unsealedSwordReleaseTime() {
	return unsealedSwordReleasePoseStart() + swordReleasePoseTransitionSeconds;
}

// 검 단계별 스킬의 타격 판정 시각을 반환한다.
double enemyHitTime(int skillIndex, int swordStage, double approachDuration) {
	if (swordStage == 3) {
		switch (skillIndex) {
		case 0: return 1.6; // downward dash slash
		case 1: return 0.5; // first stab
		case 2: return 0.2; // opening downward cut
		case 4: return 0.2; // downward strike
		case 5: return approachDuration + laevateinnSkill6HoldBeforeSlash;
		default: return 0.0;
		}
	}
	switch (skillIndex) {
	case 0: return 0.5; // stomp impact
	case 1: return 0.6; // first sword slash
	case 2: return 0.1; // first kick
	case 3: return 0.2; // kick impact
	case 4: return 1.5; // forward dash kick
	case 5: return swordStage == 0 ? 5.55 : unsealedSwordReleaseTime();
	default: return 0.0;
	}
}

// 목표 위치 변경을 속도 기반의 부드러운 이동 구간으로 예약한다.
static void scheduleSmoothMovement(SmoothMovementSegment& movement, const glm::vec3& current,
	const glm::vec3& target, bool accumulate = false) {
	const glm::vec3 unfinished = accumulate && movement.active
		? movement.targetPosition - current : glm::vec3(0.0f);
	glm::vec3 combinedTarget = current + unfinished + (target - current);
	const float fieldLimit = FIELD_HALF_EXTENT - CHARACTER_FIELD_MARGIN;
	combinedTarget.x = std::clamp(combinedTarget.x, -fieldLimit, fieldLimit);
	combinedTarget.z = std::clamp(combinedTarget.z, -fieldLimit, fieldLimit);
	movement.targetPosition = combinedTarget;
	movement.active = glm::length(combinedTarget - current) > 1e-5f;
}

// 예약된 이동을 고정 거리만큼 매 프레임 진행한다.
static void advanceSmoothMovement(SmoothMovementSegment& movement, glm::vec3& position,
	float step) {
	if (!movement.active) return;
	const glm::vec3 delta = movement.targetPosition - position;
	const float distance = glm::length(delta);
	if (distance <= step || distance <= 1e-5f) {
		position = movement.targetPosition;
		movement.active = false;
	}
	else {
		position += delta * (step / distance);
	}
}

// 이미 정해진 돌진·접근 동작이 이번 프레임에 캐릭터 이동을 점유하는지 확인한다.
static bool hasPriorityMovement(const SkillAnimationState& animation, double previousElapsed, double elapsed) {
	const auto overlaps = [previousElapsed, elapsed](double start, double duration) {
		return duration > 0.0 && elapsed >= start && previousElapsed < start + duration;
	};
	if (animation.lungeDistance > 0.0f && overlaps(animation.lungeStart, animation.lungeDuration)) return true;
	const int stage = animation.swordStageAtStart;
	const int skill = animation.skillIndex;
	if (stage == 3 && skill == 0 && overlaps(1.6, 0.45)) return true;
	if (stage == 3 && skill == 2) {
		const std::vector<SkillFrame>& frames = laevateinnSkillFrames()[2];
		const double followThroughStart = frameStartTime(frames, 12);
		if (overlaps(followThroughStart, frames[12].duration)) return true;
		const double retrievalStart = laevateinnSkill3RetrievalTime();
		const double retrievalDuration = laevateinnSkillFrames()[2].back().duration * 0.5;
		if (overlaps(retrievalStart, retrievalDuration)) return true;
	}
	if (stage == 3 && skill == 4 && overlaps(LAEVATEINN_SKILL5_DASH_START, 0.4)) return true;
	if (stage != 3 && skill == 4 && overlaps(1.5, 1.0)) return true;
	return false;
}

// action 프레임 진입을 공격 이벤트로 보고 타겟 접근·접촉 밀치기를 처리한다.
static void resolveActionAttack(App& app, SkillAnimationState& animation, size_t frameIndex,
	double actionTime, double actionDuration) {
	if (!app.enemyModel.loaded()) return;
	const int skillIndex = animation.skillIndex;
	const int stage = animation.swordStageAtStart;
	if (stage == 3 && skillIndex == 5) return; // Laevateinn 6 keeps its dedicated approach and hit timing.
	if (stage == 3 && skillIndex == 2 && frameIndex >= 8) {
		if (frameIndex == 8) {
			// 투척 직전 좌표를 고정해 기존 거리·방향 계산과 발차기 목표의 기준점으로 쓴다.
			animation.lungeOriginPosition = app.characterPose.rootPosition;
			animation.lungeOriginCaptured = true;
			glm::vec2 towardEnemy(app.enemyPosition.x - animation.lungeOriginPosition.x,
				app.enemyPosition.z - animation.lungeOriginPosition.z);
			if (glm::length(towardEnemy) > 1e-5f) {
				towardEnemy = glm::normalize(towardEnemy);
				app.characterPose.rootYaw = std::atan2(towardEnemy.x, towardEnemy.y);
				animation.thrownSwordTarget = app.enemyPosition;
				animation.thrownSwordTarget.x -= towardEnemy.x * laevateinnSkill3SwordTargetBackOffset;
				animation.thrownSwordTarget.z -= towardEnemy.y * laevateinnSkill3SwordTargetBackOffset;
				animation.thrownSwordTarget.y = FIELD_Y + 3.0f;
				animation.laevateinnSkill3TargetLocked = true;
				animation.lungeDirection = glm::vec3(towardEnemy.x, 0.0f, towardEnemy.y);
				const glm::vec2 toLockedTarget(animation.thrownSwordTarget.x - animation.lungeOriginPosition.x,
					animation.thrownSwordTarget.z - animation.lungeOriginPosition.z);
				animation.lungeDistance = std::max(0.0f, glm::length(toLockedTarget) - 3.4f);
				animation.lungeTracksSwordTip = animation.lungeDistance > 0.0f;
			}
		}
		return;
	}

	// 전용 돌진/접근 동작의 방향·목표는 기존 코드가 관리한다.
	const double dedicatedDashStart = stage == 3 ? LAEVATEINN_SKILL5_DASH_START : 1.5;
	const bool hasDedicatedMovement = (stage == 3 && (skillIndex == 5
		|| (skillIndex == 1 && frameIndex >= 7))
		|| (stage == 3 && skillIndex == 0 && actionTime >= 1.6)
		|| (skillIndex == 4 && actionTime >= dedicatedDashStart));
	const glm::vec2 fromPlayerToEnemy(app.enemyPosition.x - app.characterPose.rootPosition.x,
		app.enemyPosition.z - app.characterPose.rootPosition.z);
	float distance = glm::length(fromPlayerToEnemy);
	if (distance <= 1e-5f) return;
	const glm::vec2 towardEnemy = fromPlayerToEnemy / distance;
	const float lockOnRange = ENEMY_LOCKON_RADIUS;
	if (!hasDedicatedMovement && distance <= lockOnRange) {
		const float minimumDistance = enemyMinimumAttackDistance
			+ ((stage != 3 && (skillIndex == 1 || skillIndex == 5)
				|| (stage == 3 && skillIndex == 4)
				|| (stage == 3 && skillIndex == 1 && frameIndex >= 6)) ? 1.0f : 0.0f);
		const float travel = distance - minimumDistance;
		if (travel > 0.0f) {
			app.characterPose.rootYaw = std::atan2(towardEnemy.x, towardEnemy.y);
			glm::vec3 next = app.characterPose.rootPosition + glm::vec3(towardEnemy.x, 0.0f, towardEnemy.y) * travel;
			const float fieldLimit = FIELD_HALF_EXTENT - CHARACTER_FIELD_MARGIN;
			next.x = std::clamp(next.x, -fieldLimit, fieldLimit);
			next.z = std::clamp(next.z, -fieldLimit, fieldLimit);
			scheduleSmoothMovement(animation.autoTargetMovement, app.characterPose.rootPosition,
				next);
		}
		else if (travel < 0.0f) {
			const glm::vec3 away(-towardEnemy.x, 0.0f, -towardEnemy.y);
			glm::vec3 next = app.characterPose.rootPosition + away * -travel;
			const float fieldLimit = FIELD_HALF_EXTENT - CHARACTER_FIELD_MARGIN;
			next.x = std::clamp(next.x, -fieldLimit, fieldLimit);
			next.z = std::clamp(next.z, -fieldLimit, fieldLimit);
			scheduleSmoothMovement(animation.autoTargetMovement, app.characterPose.rootPosition,
				next);
		}
	}
	const glm::vec2 contact(app.enemyPosition.x - app.characterPose.rootPosition.x,
		app.enemyPosition.z - app.characterPose.rootPosition.z);
	const float contactDistance = glm::length(contact);
	if (contactDistance > ENEMY_SKILL_HIT_RADIUS) return;
	const glm::vec2 pushDirection = contactDistance > 1e-5f ? contact / contactDistance : towardEnemy;
	app.enemyYaw = std::atan2(-pushDirection.x, -pushDirection.y);
	app.enemyYawSet = true;
	app.enemyHasBeenHit = true;
	animation.enemyHurtActive = true;
	animation.enemyHurtUntil = std::max(animation.enemyHurtUntil, actionTime + actionDuration);
	const bool laevateinnSkill2NoKnockback = stage == 3 && skillIndex == 1 && frameIndex >= 6;
	const float knockback = laevateinnSkill2NoKnockback ? 0.0f
		: stage == 3 && skillIndex == 2 && frameIndex == 7
			? 10.0f : enemyActionKnockbackDistance;
	if (knockback > 0.0f) {
		glm::vec3 target = app.enemyPosition
			+ glm::vec3(pushDirection.x * knockback, 0.0f, pushDirection.y * knockback);
		const float fieldLimit = FIELD_HALF_EXTENT - CHARACTER_FIELD_MARGIN;
		target.x = std::clamp(target.x, -fieldLimit, fieldLimit);
		target.z = std::clamp(target.z, -fieldLimit, fieldLimit);
		scheduleSmoothMovement(animation.enemyKnockbackMovement, app.enemyPosition,
			target, true);
	}
}

// One held action pose replaces the procedural arm oscillation before the blade is thrown.
// 검날을 던지기 직전 손을 손잡이 방향으로 둔 자세를 반환한다.
const SkillActionPose& unsealedSwordPreThrowPose() {
	static const SkillActionPose pose = action(
		-0.22f, 1.35f, 0.0f, -0.9f, 1.5f, -0.3f, -1.6f, -0.8f, 0.05f, -0.22f, 0.32f, 0.0f, 0.0f, 1.2f, glm::vec3(0.0f, 0.0f, 0.0f),1.0f);
	return pose;
}

// 경과 시각에 맞는 프레임 자세를 찾아 앞뒤 자세를 부드럽게 연결한다.
SkillActionPose poseAtFrames(const std::vector<SkillFrame>& frames, double elapsed) {
	const SkillActionPose neutral{};
	double cursor = 0.0;
	SkillActionPose previous = neutral;
	for (const SkillFrame& frame : frames) {
		if (elapsed < cursor + frame.duration) {
			const double transition = std::min(0.14, frame.duration * 0.55);
			const float t = transition > 0.0
				? static_cast<float>(std::clamp((elapsed - cursor) / transition, 0.0, 1.0)) : 1.0f;
			const float smooth = t * t * (3.0f - 2.0f * t);
			return mixPose(previous, frame.pose, smooth);
		}
		cursor += frame.duration;
		previous = frame.pose;
	}
	const float t = static_cast<float>(std::clamp((elapsed - cursor) / 0.16, 0.0, 1.0));
	return mixPose(previous, neutral, t * t * (3.0f - 2.0f * t));
}

// 레바테인 6번의 접근·준비·가로베기·종료 자세를 시각에 따라 계산한다.
SkillActionPose laevateinnSkill6Pose(double elapsed, double approachDuration) {
	const SkillActionPose walkPose = action(0.12f, 0.32f, 0.0f, 0.0f, 0.0f,
		0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.02f);
	const double slashTime = approachDuration + laevateinnSkill6HoldBeforeSlash;
	if (elapsed < approachDuration) {
		SkillActionPose pose = walkPose;
		const float stride = std::sin(static_cast<float>(elapsed * 10.6814));
		pose.leftLegPitch = stride * 0.42f;
		pose.rightLegPitch = -stride * 0.42f;
		pose.leftKneeFlex = -std::max(0.0f, -stride) * 0.55f;
		pose.rightKneeFlex = -std::max(0.0f, stride) * 0.55f;
		pose.capeRotationX = 0.24f + 0.08f * std::sin(static_cast<float>(elapsed * 10.6814));
		return pose;
	}
	if (elapsed < approachDuration + 0.25) {
		const float t = static_cast<float>(std::clamp((elapsed - approachDuration) / 0.25, 0.0, 1.0));
		return mixPose(walkPose, laevateinnsuperslashPose(), t * t * (3.0f - 2.0f * t));
	}
	if (elapsed < slashTime) return laevateinnsuperslashPose();

	if (elapsed < slashTime + 0.1) {
		const float t = static_cast<float>(std::clamp((elapsed - slashTime) / 0.1, 0.0, 1.0));
		return mixPose(laevateinnsuperslashPose(), action(0.5f, -0.5f, 0.0f, -0.6f, 0.72f, -0.1f, -0.72f, -0.2f, -0.30f, -1.4f, -0.05f, 0.1f, 0.0f, 0.0f, glm::vec3(0.0f, 0.0f, 1.0f), 0.8f), t * t * (3.0f - 2.0f * t));
	}
	
	if (elapsed < slashTime + 0.3) {
		const float t = static_cast<float>(std::clamp((elapsed - slashTime) / 0.3, 0.0, 1.0));
		return mixPose(action(0.5f, -0.5f, 0.0f, -0.6f, 0.72f, -0.1f, -0.72f, -0.2f, -0.30f, -1.4f, -0.05f, 0.1f, 0.0f, 0.0f, glm::vec3(0.0f, 0.0f, 1.0f), 0.8f), laevateinnSkill6SlashPose(), t * t * (3.0f - 2.0f * t));
	}
	const float t = static_cast<float>(std::clamp((elapsed - slashTime - 4.8) / 1.0, 0.0, 1.0));
	return mixPose(laevateinnSkill6SlashPose(), SkillActionPose{}, t * t * (3.0f - 2.0f * t));
}

// 시작 검 단계와 스킬 번호에 맞춰 현재 재생할 자세를 선택한다.
SkillActionPose poseAt(int skillIndex, double elapsed, int swordStageAtStart, double approachDuration) {
	if (skillIndex < 0 || skillIndex >= 6) return {};
	if (swordStageAtStart == 3) {
		if (skillIndex == 5) return laevateinnSkill6Pose(elapsed, approachDuration);
		return poseAtFrames(laevateinnSkillFrames()[skillIndex], elapsed);
	}
	if (skillIndex != 5 || swordStageAtStart < 1 || swordStageAtStart > 2) {
		return poseAtFrames(sealedSkillFrames()[skillIndex], elapsed);
	}

	const auto& comboFrames = sealedSkillFrames()[1];
	const auto& comboPoses = swordComboPoses();
	const double comboEnd = unsealedSwordPullbackStart();
	const double pullbackEnd = unsealedSwordPullbackEnd();
	const double preThrowHoldEnd = unsealedSwordReleasePoseStart();
	const double releaseTime = unsealedSwordReleaseTime();
	if (elapsed < comboEnd) return poseAtFrames(comboFrames, elapsed);
	if (elapsed < pullbackEnd) {
		const float t = static_cast<float>(std::clamp(
			(elapsed - comboEnd) / swordPullbackTransitionSeconds, 0.0, 1.0));

		return mixPose(comboPoses[6], unsealedSwordPreThrowPose(), t * t * (3.0f - 2.0f * t));
	}
	if (elapsed < preThrowHoldEnd) {
		const int holdStep = static_cast<int>(std::floor((elapsed - pullbackEnd) / 0.1));
		return holdStep % 2 == 0 ? mixPose(comboPoses[5], unsealedSwordPreThrowPose(), 0.1f) : mixPose(unsealedSwordPreThrowPose(), comboPoses[5], 0.1f);
	}
	if (elapsed < releaseTime) {
		const float t = static_cast<float>(std::clamp(
			(elapsed - preThrowHoldEnd) / swordReleasePoseTransitionSeconds, 0.0, 1.0));
		return mixPose(unsealedSwordPreThrowPose(), comboPoses[6], t * t * (3.0f - 2.0f * t));
	}
	const double recoveryStart = releaseTime
		+ static_cast<double>(unsealedSwordFlightDistance / unsealedSwordForwardSpeed);
	if (elapsed < recoveryStart) return comboPoses[6];
	const float recoveryT = static_cast<float>(std::clamp(
		(elapsed - recoveryStart) / unsealedSwordRecoverySeconds, 0.0, 1.0));
	return mixPose(comboPoses[6], SkillActionPose{}, recoveryT * recoveryT * (3.0f - 2.0f * recoveryT));
}

// 스킬 자세의 관절 회전과 몸통·이동 값을 캐릭터 기본 자세에 적용한다.
CharacterPose applyPose(const CharacterPose& base, const SkillActionPose& skillPose) {
	CharacterPose pose = base;
	const glm::vec3 upperArm = rotateY(rotateX(rotateZ(base.leftElbow - base.leftShoulder,
		skillPose.armLift), skillPose.armReach), skillPose.armYaw);
	const glm::vec3 lowerArm = rotateY(rotateX(rotateZ(base.leftHandTip - base.leftElbow,
		skillPose.armLift + skillPose.elbowBend), skillPose.armReach), skillPose.armYaw);
	pose.leftElbow = base.leftShoulder + upperArm;
	pose.leftHandTip = pose.leftElbow + lowerArm;
	pose.leftKnee = base.leftHip + rotateX(base.leftKnee - base.leftHip, -skillPose.leftLegPitch);
	pose.leftFootBase = pose.leftKnee + rotateX(base.leftFootBase - base.leftKnee,
		-(skillPose.leftLegPitch + skillPose.leftKneeFlex));
	pose.rightKnee = base.rightHip + rotateX(base.rightKnee - base.rightHip, -skillPose.rightLegPitch);
	pose.rightFootBase = pose.rightKnee + rotateX(base.rightFootBase - base.rightKnee,
		-(skillPose.rightLegPitch + skillPose.rightKneeFlex));
	const glm::vec3 forward(std::sin(base.rootYaw), 0.0f, std::cos(base.rootYaw));
	pose.rootPosition += glm::vec3(0.0f, skillPose.rootY, 0.0f) + forward * skillPose.forward;
	pose.torsoRotationX = base.torsoRotationX + skillPose.torsoRotationX;
	pose.torsoRotationY = base.torsoRotationY + skillPose.torsoRotationY;
	pose.torsoRotationZ = base.torsoRotationZ + skillPose.torsoRotationZ;
	pose.heldSwordDirection = skillPose.heldSwordDirection;
	pose.heldSwordRotationY = skillPose.heldSwordRotationY;
	pose.capeRotationX = base.capeRotationX + skillPose.capeRotationX;
	return pose;
}

// 모델 행렬을 한 점에 적용해 변환된 좌표를 구한다.
glm::vec3 transformPoint(const glm::mat4& transform, const glm::vec3& point) {
	return glm::vec3(transform * glm::vec4(point, 1.0f));
}

// 땅에 박힌 검날의 방향을 캐릭터가 바라보는 방향에 맞춘다.
glm::vec3 swordPlantDirection(const App& app) {
	return glm::normalize(glm::vec3(
		std::sin(app.characterPose.rootYaw), 0.0f, std::cos(app.characterPose.rootYaw)));
}
// 검 모델의 기본 세로축을 지정한 비행 방향에 맞춘다.
glm::mat4 alignPositiveY(const glm::vec3& direction) {
	const glm::vec3 source(0.0f, 1.0f, 0.0f);
	const glm::vec3 target = glm::normalize(direction);
	const float cosine = std::clamp(glm::dot(source, target), -1.0f, 1.0f);
	if (cosine > 0.999999f) return glm::mat4(1.0f);
	if (cosine < -0.999999f) return glm::rotate(glm::mat4(1.0f), 3.14159265f, glm::vec3(1.0f, 0.0f, 0.0f));
	return glm::rotate(glm::mat4(1.0f), std::acos(cosine), glm::normalize(glm::cross(source, target)));
}

// 레바테인 3번 발차기 동안 투척 지점의 검 끝에 오른발이 닿는 캐릭터 목표 좌표를 구한다.
static glm::vec3 laevateinnSkill3KickTarget(const App& app, const SkillAnimationState& animation) {
	CharacterPose basePose = app.characterPose;
	basePose.rootPosition = animation.lungeOriginCaptured
		? animation.lungeOriginPosition : app.characterPose.rootPosition;
	const SkillActionPose kickPose = poseAt(animation.skillIndex,
		animation.lungeStart + animation.lungeDuration, animation.swordStageAtStart, animation.lungeDuration);
	const CharacterPose posed = applyPose(basePose, kickPose);
	const glm::vec3 rightFootAtKick = posed.rootPosition + rotateY(posed.rightFootBase, posed.rootYaw);

	glm::vec3 swordGripEnd = animation.thrownSwordTarget;
	const ObjModel& thrownSword = app.thrownSwordModels[3];
	if (thrownSword.loaded()) {
		glm::vec3 swordDirection = animation.thrownSwordPlanted
			? animation.thrownSwordDirection
			: glm::vec3(std::sin(basePose.rootYaw), 0.0f, std::cos(basePose.rootYaw));
		if (glm::length(swordDirection) <= 1e-5f) swordDirection = glm::vec3(0.0f, 1.0f, 0.0f);
		const glm::mat4 swordTransform = glm::translate(glm::mat4(1.0f), animation.thrownSwordTarget)
			* alignPositiveY(swordDirection);
		// 검 끝에서 손잡이 끝으로 로컬 y축을 따라 목표점을 옮긴다.
		swordGripEnd = transformPoint(swordTransform, thrownSword.swordGripAnchor());
	}

	glm::vec3 target = basePose.rootPosition + (swordGripEnd - rightFootAtKick);
	target.y = basePose.rootPosition.y;
	const float fieldLimit = FIELD_HALF_EXTENT - CHARACTER_FIELD_MARGIN;
	target.x = std::clamp(target.x, -fieldLimit, fieldLimit);
	target.z = std::clamp(target.z, -fieldLimit, fieldLimit);
	return target;
}
}

// 레바테인 3번에서 검이 손을 떠나는 프레임 시간을 반환한다.
double laevateinnSkill3ThrowTime() {
	return laevateinnSkill3FrameEventTime(&SkillFrame::swordThrowOnEnter);
}

// 검 비행 종료 후 발차기 돌진이 시작되는 시간을 반환한다.
double laevateinnSkill3KickStartTime() {
	return laevateinnSkill3ThrowTime() + LAEVATEINN_SKILL3_FLIGHT_TIME;
}

// 레바테인 3번에서 검 회수 동작이 시작되는 시간을 반환한다.
double laevateinnSkill3RetrievalTime() {
	return laevateinnSkill3FrameEventTime(&SkillFrame::swordRetrievalOnEnter);
}

// 스킬·검 단계별 총 애니메이션 길이를 초 단위로 계산한다.
double skillAnimationSeconds(int skillIndex, int swordStage) {
	if (skillIndex < 0 || skillIndex >= 6) return 0.0;
	if (swordStage == 3) {
		if (skillIndex == 5) return laevateinnSkill6HoldBeforeSlash
			+ 0.6 + laevateinnSkill6PostSlashWait + 0.16;
		return 0.16 + frameSequenceDuration(laevateinnSkillFrames()[skillIndex]);
	}
	if (skillIndex == 5 && swordStage >= 1 && swordStage <= 2) {
		return unsealedSwordReleaseTime() + 0.16;
	}
	double total = 0.16; // blend back to the idle pose after the final reference frame
	return total + frameSequenceDuration(sealedSkillFrames()[skillIndex]);
}

// 검 단계와 스킬에 지정된 오른발 동작 프레임인지 확인해 정지 시점 이펙트를 허용한다.
bool rightFootHexEffectActive(int skillIndex, int swordStage, double elapsed, double postThrowDashEnd) {
	if (swordStage < 0 || swordStage > 3 || skillIndex < 0 || skillIndex >= 6) return false;
	std::array<size_t, 4> effectFrames{};
	size_t effectFrameCount = 0;
	const std::vector<SkillFrame>* frames = nullptr;
	if (swordStage == 3) {
		frames = &laevateinnSkillFrames()[skillIndex];
		switch (skillIndex) {
		case 0: effectFrames = { 1, 0, 0, 0 }; effectFrameCount = 1; break;
		case 1: effectFrames = { 1, 3, 5, 0 }; effectFrameCount = 3; break;
		case 2: {
			if (postThrowDashEnd < 0.0) return false;
			// 검을 던진 뒤 검 위치로 날아가는 첫 돌진이 끝난 직후에만 생성한다.
			constexpr double postDashEffectWindow = 0.2;
			return elapsed >= postThrowDashEnd && elapsed < postThrowDashEnd + postDashEffectWindow;
		}
		default: return false;
		}
	}
	else {
		frames = &sealedSkillFrames()[skillIndex];
		switch (skillIndex) {
		case 0: effectFrames = { 1, 3, 0, 0 }; effectFrameCount = 2; break;
		case 2: effectFrames = { 1, 3, 5, 7 }; effectFrameCount = 4; break; // frame 7 is the only stomp; frame 4 is excluded.
		case 3: effectFrames = { 1, 3, 0, 0 }; effectFrameCount = 2; break;
		case 4: effectFrames = { 1, 3, 0, 0 }; effectFrameCount = 2; break;
		default: return false;
		}
	}
	for (size_t i = 0; i < effectFrameCount; ++i) {
		const size_t frameIndex = effectFrames[i];
		if (frameIndex >= frames->size()) continue;
		const double start = frameStartTime(*frames, frameIndex);
		const double duration = (*frames)[frameIndex].duration;
		// 목표 포즈로의 시작 블렌드가 끝난 뒤 안정된 동작에서만 생성한다.
		const double poseBlendDuration = std::min(0.14, duration * 0.55);
		if (elapsed >= start + poseBlendDuration && elapsed < start + duration) return true;
	}
	return false;
}

// 3번 스킬의 첫 rightLegStompAndLeftKneel 프레임에는 남아 있는 발 이펙트도 출력하지 않는다.
bool rightFootHexEffectSuppressed(int skillIndex, int swordStage, double elapsed) {
	if (skillIndex != 2 || swordStage < 0 || swordStage > 2) return false;
	const std::vector<SkillFrame>& frames = sealedSkillFrames()[skillIndex];
	constexpr size_t firstStompFrame = 4;
	const double start = frameStartTime(frames, firstStompFrame);
	return elapsed >= start && elapsed < start + frames[firstStompFrame].duration;
}

// 스킬 애니메이션 재생 슬롯이 활성 상태인지 확인한다.
bool skillAnimationActive(const App& app) {
	return app.skillAnimation.skillIndex >= 0;
}

// 봉인 해제 1·2단계 6번의 좌우로 검을 흔드는 구간은 궤적 샘플을 생략한다.
bool suppressSkillSwordTrail(const App& app) {
	const SkillAnimationState& animation = app.skillAnimation;
	return skillAnimationActive(app)
		&& animation.skillIndex == 5
		&& (animation.swordStageAtStart == 1 || animation.swordStageAtStart == 2)
		&& animation.elapsed >= unsealedSwordPullbackEnd()
		&& animation.elapsed < unsealedSwordReleasePoseStart();
}

// 활성 스킬의 진행 시각을 현재 캐릭터 관절 자세로 변환한다.
CharacterPose animatedSkillPose(const App& app) {
	if (!skillAnimationActive(app)) return app.characterPose;
	return applyPose(app.characterPose, poseAt(app.skillAnimation.skillIndex,
		app.skillAnimation.elapsed, app.skillAnimation.swordStageAtStart, app.skillAnimation.lungeDuration));
}

// 프레임 시간, 적 타격, 이동, 효과음·보이스와 검 투사체 상태를 갱신한다.
void updateSkillAnimation(App& app, float deltaTime, double now) {
	if (!skillAnimationActive(app) || deltaTime <= 0.0f) return;
	SkillAnimationState& animation = app.skillAnimation;
	const int skillIndex = animation.skillIndex;
	const double previousElapsed = animation.elapsed;
	animation.elapsed = std::min(animation.duration, animation.elapsed + static_cast<double>(deltaTime));
	if (hasPriorityMovement(animation, previousElapsed, animation.elapsed)) {
		// 기존 돌진·접근 이동이 시작되면 오토 타겟 이동을 취소해 위치를 덮어쓰지 않게 한다.
		animation.autoTargetMovement.active = false;
	}
	else {
		advanceSmoothMovement(animation.autoTargetMovement, app.characterPose.rootPosition,
			autoTargetCharacterStepPerFrame);
		const float characterLimit = FIELD_HALF_EXTENT - CHARACTER_FIELD_MARGIN;
		app.characterPose.rootPosition.x = std::clamp(app.characterPose.rootPosition.x, -characterLimit, characterLimit);
		app.characterPose.rootPosition.z = std::clamp(app.characterPose.rootPosition.z, -characterLimit, characterLimit);
	}
	advanceSmoothMovement(animation.enemyKnockbackMovement, app.enemyPosition, enemyKnockbackStepPerFrame);
	const float enemyLimit = FIELD_HALF_EXTENT - CHARACTER_FIELD_MARGIN;
	app.enemyPosition.x = std::clamp(app.enemyPosition.x, -enemyLimit, enemyLimit);
	app.enemyPosition.z = std::clamp(app.enemyPosition.z, -enemyLimit, enemyLimit);
	// 정해진 구간 동안 캐릭터를 전진시키고 필드 경계 안에 위치시킨다.
	if (animation.lungeDistance > 0.0f && animation.lungeDuration > 0.0) {
		const auto smoothProgress = [](double value) {
			const float t = static_cast<float>(std::clamp(value, 0.0, 1.0));
			return t * t * (3.0f - 2.0f * t);
		};
		const double previousProgress = smoothProgress((previousElapsed - animation.lungeStart) / animation.lungeDuration);
		const double currentProgress = smoothProgress((animation.elapsed - animation.lungeStart) / animation.lungeDuration);
		if (animation.lungeTracksSwordTip) {
			const bool lungeStarted = previousElapsed < animation.lungeStart
				&& animation.elapsed >= animation.lungeStart;
			const bool lungeInProgress = animation.elapsed >= animation.lungeStart
				&& previousElapsed < animation.lungeStart + animation.lungeDuration;
			if (lungeStarted) animation.lungeStartPosition = app.characterPose.rootPosition;
			if (lungeInProgress) {
				animation.lungeTargetPosition = laevateinnSkill3KickTarget(app, animation);
				glm::vec3 nextPosition = animation.lungeStartPosition
					+ (animation.lungeTargetPosition - animation.lungeStartPosition)
					* static_cast<float>(currentProgress);
				const float fieldLimit = FIELD_HALF_EXTENT - CHARACTER_FIELD_MARGIN;
				nextPosition.x = std::clamp(nextPosition.x, -fieldLimit, fieldLimit);
				nextPosition.z = std::clamp(nextPosition.z, -fieldLimit, fieldLimit);
				app.characterPose.rootPosition = nextPosition;
				if (currentProgress >= 1.0) {
					app.characterPose.rootPosition = animation.lungeTargetPosition;
					animation.lungeTracksSwordTip = false;
				}
			}
		}
		else {
			const float stepDistance = animation.lungeDistance
				* static_cast<float>(currentProgress - previousProgress);
			if (stepDistance > 0.0f) {
				glm::vec3 nextPosition = app.characterPose.rootPosition + animation.lungeDirection * stepDistance;
				const float fieldLimit = FIELD_HALF_EXTENT - CHARACTER_FIELD_MARGIN;
				nextPosition.x = std::clamp(nextPosition.x, -fieldLimit, fieldLimit);
				nextPosition.z = std::clamp(nextPosition.z, -fieldLimit, fieldLimit);
				app.characterPose.rootPosition = nextPosition;
			}
		}
	}
	// 타격 시각에 적과의 거리를 확인해 피격 방향과 상태를 설정한다.
	if (animation.enemyHitPending && !animation.enemyHitResolved
		&& animation.elapsed >= enemyHitTime(skillIndex, animation.swordStageAtStart, animation.lungeDuration)) {
		const glm::vec2 toEnemy(app.enemyPosition.x - app.characterPose.rootPosition.x,
			app.enemyPosition.z - app.characterPose.rootPosition.z);
		if (app.enemyModel.loaded() && glm::dot(toEnemy, toEnemy)
			<= ENEMY_SKILL_HIT_RADIUS * ENEMY_SKILL_HIT_RADIUS) {
			const glm::vec2 toPlayer = -toEnemy;
			app.enemyYaw = std::atan2(toPlayer.x, toPlayer.y);
			app.enemyYawSet = true;
			app.enemyHasBeenHit = true;
			const glm::vec2 pushDirection = glm::normalize(toEnemy);
			glm::vec3 target = app.enemyPosition + glm::vec3(
				pushDirection.x * enemyActionKnockbackDistance, 0.0f,
				pushDirection.y * enemyActionKnockbackDistance);
			const float fieldLimit = FIELD_HALF_EXTENT - CHARACTER_FIELD_MARGIN;
			target.x = std::clamp(target.x, -fieldLimit, fieldLimit);
			target.z = std::clamp(target.z, -fieldLimit, fieldLimit);
			scheduleSmoothMovement(animation.enemyKnockbackMovement, app.enemyPosition,
				target, true);
			animation.enemyHitResolved = true;
		}
	}
	// 프레임 진입 시점에 해당 단계의 음성과 효과음을 재생한다.
	const std::vector<SkillFrame>& actionFrames = animation.swordStageAtStart == 3
		? laevateinnSkillFrames()[skillIndex] : sealedSkillFrames()[skillIndex];
	double actionStart = 0.0;
	for (size_t actionIndex = 0; actionIndex < actionFrames.size(); ++actionIndex) {
		const SkillFrame& frame = actionFrames[actionIndex];
		const bool actionEntered = (actionStart <= 0.0 && previousElapsed <= 0.0 && animation.elapsed > 0.0)
			|| (actionStart > 0.0 && previousElapsed < actionStart && animation.elapsed >= actionStart);
		if (actionEntered && frame.duration > 0.0) {
			resolveActionAttack(app, animation, actionIndex, actionStart, frame.duration);
		}
		if (animation.swordStageAtStart <= 2) {
			const double soundEffectStart = actionStart
				+ (animation.swordStageAtStart >= 1 ? frame.unsealedSoundEffectDelay : 0.0);
			const bool enteringAtStart = soundEffectStart <= 0.0 && previousElapsed <= 0.0 && animation.elapsed > 0.0;
			const bool crossedActionStart = previousElapsed < soundEffectStart && animation.elapsed >= soundEffectStart;
			if (enteringAtStart || crossedActionStart) {
				const std::vector<const wchar_t*>& soundEffects = animation.swordStageAtStart == 0
					? frame.soundEffectsOnEnter
					: animation.swordStageAtStart == 1
						? frame.stage1SoundEffectsOnEnter
						: frame.stage2SoundEffectsOnEnter.empty()
							? frame.stage1SoundEffectsOnEnter : frame.stage2SoundEffectsOnEnter;
				for (const wchar_t* soundEffect : soundEffects) {
					if (soundEffect) playSkillSoundEffect(app, soundEffect, now);
				}
			}
		}
		else if (animation.swordStageAtStart == 3) {
			const bool enteringAtStart = actionStart <= 0.0 && previousElapsed <= 0.0 && animation.elapsed > 0.0;
			const bool crossedActionStart = previousElapsed < actionStart && animation.elapsed >= actionStart;
			if (enteringAtStart || crossedActionStart) {
				for (const wchar_t* soundEffect : frame.soundEffectsOnEnter) {
					if (soundEffect) playSkillSoundEffect(app, soundEffect, now);
				}
			}
		}
		// 봉인 해제 6번의 같은 프레임은 단계별 지정 보이스를 우선 사용한다.
		const wchar_t* voiceFile = frame.voiceOnEnter;
		if (animation.swordStageAtStart == 1 && frame.stage1VoiceOnEnter) {
			voiceFile = frame.stage1VoiceOnEnter;
		}
		else if (animation.swordStageAtStart == 2 && frame.stage2VoiceOnEnter) {
			voiceFile = frame.stage2VoiceOnEnter;
		}
		if (voiceFile) {
			const bool enteringAtStart = actionStart <= 0.0 && previousElapsed <= 0.0 && animation.elapsed > 0.0;
			const bool crossedActionStart = previousElapsed < actionStart && animation.elapsed >= actionStart;
			if ((enteringAtStart || crossedActionStart)
				&& (animation.voiceCueMask & frame.voiceCueBit) == 0) {
				animation.voiceCueMask |= frame.voiceCueBit;
				playSkillVoice(app, voiceFile, now);
			}
		}
		actionStart += frame.duration;
	}
	// 프레임 경계와 별도로 지정한 효과음 시각을 한 번씩 감지한다.
	const auto crossedSkillTime = [previousElapsed, &animation](double time) {
		return (previousElapsed < time && animation.elapsed >= time)
			|| (time <= 0.0 && previousElapsed <= 0.0 && animation.elapsed > 0.0);
	};
	if (animation.swordStageAtStart == 0 && skillIndex == 5) {
		const double actionVoiceTime = sealedSkill6ThrowTime();
		if (crossedSkillTime(actionVoiceTime) && (animation.voiceCueMask & 0x2u) == 0) {
			animation.voiceCueMask |= 0x2u;
			playSkillVoice(app, L"9SV-BAT3-BR2-1.wav", now);
		}
	}
	if (animation.swordStageAtStart == 3 && skillIndex == 0) {
		const double combo2Start = frameStartTime(laevateinnSkillFrames()[0], 3);
		const double flourishTime = combo2Start + 0.2;
		if (crossedSkillTime(flourishTime) && (animation.soundEffectCueMask & 0x1u) == 0) {
			animation.soundEffectCueMask |= 0x1u;
			playSkillSoundEffect(app, L"middlefather_f_1.wav", now);
		}
		for (int repeat = 0; repeat < 3; ++repeat) {
			const unsigned cueBit = 0x2u << repeat;
			if (crossedSkillTime(flourishTime + repeat * 0.1)
				&& (animation.soundEffectCueMask & cueBit) == 0) {
				animation.soundEffectCueMask |= cueBit;
				playSkillSoundEffect(app, L"Sword_Hori.wav", now);
			}
		}
	}
	if (animation.swordStageAtStart == 3 && skillIndex == 2) {
		if (animation.lungeDuration > 0.0
			&& crossedSkillTime(animation.lungeStart + animation.lungeDuration)
			&& (animation.soundEffectCueMask & 0x10u) == 0) {
			animation.soundEffectCueMask |= 0x10u;
			playSkillSoundEffect(app, L"middlefather_4_1.wav", now);
		}
		const double retrievalStart = laevateinnSkill3RetrievalTime();
		const double retrievalDuration = laevateinnSkillFrames()[2].back().duration;
		if (crossedSkillTime(retrievalStart + retrievalDuration * 0.25)
			&& (animation.soundEffectCueMask & 0x20u) == 0) {
			animation.soundEffectCueMask |= 0x20u;
			playSkillSoundEffect(app, L"middlefather_4_2.wav", now);
			playSkillSoundEffect(app, L"middlefather_f_1-2.wav", now);
		}
	}
	if (animation.swordStageAtStart == 3 && skillIndex == 5) {
		if (crossedSkillTime(0.0) && (animation.soundEffectCueMask & 0x40u) == 0) {
			animation.soundEffectCueMask |= 0x40u;
			playSpatialSkillSoundEffect(app, L"middleswordsq_1.wav", now);
		}
		if (crossedSkillTime(animation.lungeDuration)
			&& (animation.soundEffectCueMask & 0x80u) == 0) {
			animation.soundEffectCueMask |= 0x80u;
			setSkillSoundEffectVolume(app, L"middleswordsq_1.wav", 0.5f);
			playSpatialSkillSoundEffect(app, L"middleswordsq_2.wav", now);
		}
		const double slashTime = animation.lungeDuration + laevateinnSkill6HoldBeforeSlash;
		if (crossedSkillTime(slashTime) && (animation.soundEffectCueMask & 0x100u) == 0) {
			animation.soundEffectCueMask |= 0x100u;
			stopSkillSoundEffect(app, L"middleswordsq_1.wav");
			stopSkillSoundEffect(app, L"middleswordsq_2.wav");
			playSpatialSkillSoundEffect(app, L"middleswordsq_3.wav", now);
		}
	}
	if ((animation.swordStageAtStart == 1 || animation.swordStageAtStart == 2) && skillIndex == 5) {
		const auto crossedActionStart = [previousElapsed, &animation](double start) {
			return (previousElapsed < start && animation.elapsed >= start)
				|| (start <= 0.0 && previousElapsed <= 0.0 && animation.elapsed > 0.0);
		};
		// 검을 등에서 당기기 시작하고 해방 동작에 들어가는 시점에 보이스를 재생한다.
		if (crossedActionStart(unsealedSwordPullbackStart())
			&& (animation.soundEffectCueMask & 0x1u) == 0) {
			animation.soundEffectCueMask |= 0x1u;
			if (animation.swordStageAtStart == 1) {
				playSkillSoundEffect(app, L"middlefather_rl_2.wav", now);
				playSkillSoundEffect(app, L"middlefather_ch_1.wav", now);
			}
			else {
				playSkillSoundEffect(app, L"middlefather_ch_1.wav", now);
				playSkillSoundEffect(app, L"middlefather_of_1.wav", now);
			}
		}
		if (crossedActionStart(unsealedSwordPullbackStart())
			&& (animation.voiceCueMask & 0x2u) == 0) {
			animation.voiceCueMask |= 0x2u;
			playSkillVoice(app, L"9SV-BAT3-BR1-2-01.wav", now);
		}
		if (crossedActionStart(unsealedSwordReleasePoseStart())
			&& (animation.soundEffectCueMask & 0x2u) == 0) {
			animation.soundEffectCueMask |= 0x2u;
			if (animation.swordStageAtStart == 1) {
				playSkillSoundEffect(app, L"middlefather_f_1.wav", now);
				playSkillSoundEffect(app, L"middlefather_of_1.wav", now);
			}
			else {
				playSkillSoundEffect(app, L"middlefather_0_9-2.wav", now);
				playSkillSoundEffect(app, L"middlefather_f_1-1.wav", now);
			}
		}
		if (animation.swordStageAtStart == 1
			&& crossedActionStart(unsealedSwordReleasePoseStart())
			&& (animation.voiceCueMask & 0x4u) == 0) {
			animation.voiceCueMask |= 0x4u;
			playSkillVoice(app, L"9SV-BAT3-BR2-2-02.wav", now);
		}
		if (animation.swordStageAtStart == 2) {
			const std::vector<SkillFrame>& comboFrames = sealedSkillFrames()[5];
			double combo5Start = 0.0;
			for (size_t frameIndex = 0; frameIndex < 5; ++frameIndex) {
				combo5Start += comboFrames[frameIndex].duration;
			}
			const double combo6SoundStart = combo5Start + comboFrames[5].duration
				+ comboFrames[6].unsealedSoundEffectDelay;
			const double betweenCombo5And6 = (combo5Start + combo6SoundStart) * 0.5;
			if (crossedActionStart(betweenCombo5And6)
				&& (animation.soundEffectCueMask & 0x4u) == 0) {
				animation.soundEffectCueMask |= 0x4u;
				playSkillSoundEffect(app, L"middlefather_f_1-1.wav", now);
			}
		}
	}
	if (animation.swordStageAtStart == 3 && skillIndex == 5) {
		const auto crossedActionStart = [previousElapsed, &animation](double start) {
			return (previousElapsed < start && animation.elapsed >= start)
				|| (start <= 0.0 && previousElapsed <= 0.0 && animation.elapsed > 0.0);
		};
		// These cues are bound to the transition into the wind-up and horizontal-cut poses.
		if (crossedActionStart(animation.lungeDuration) && (animation.voiceCueMask & 0x1u) == 0) {
			animation.voiceCueMask |= 0x1u;
			playSkillVoice(app, L"kidslash1.wav", now);
		}
		if (crossedActionStart(animation.lungeDuration + laevateinnSkill6HoldBeforeSlash)
			&& (animation.voiceCueMask & 0x2u) == 0) {
			animation.voiceCueMask |= 0x2u;
			playSkillVoice(app, L"kidslash2.wav", now);
		}
	}
	// 레바테인 3번의 bulls_eye 동작에서 캐릭터·적·박힌 검을 함께 3만큼 전진시킨다.
	if (animation.swordStageAtStart == 3 && skillIndex == 2) {
		const std::vector<SkillFrame>& frames = laevateinnSkillFrames()[2];
		const double followThroughStart = frameStartTime(frames, 12);
		const double followThroughDuration = frames[12].duration;
		const double previousProgress = std::clamp(
			(previousElapsed - followThroughStart) / followThroughDuration, 0.0, 1.0);
		const double currentProgress = std::clamp(
			(animation.elapsed - followThroughStart) / followThroughDuration, 0.0, 1.0);
		const float forwardStep = 3.0f * static_cast<float>(currentProgress - previousProgress);
		if (forwardStep > 0.0f) {
			const glm::vec3 forward(std::sin(app.characterPose.rootYaw), 0.0f,
				std::cos(app.characterPose.rootYaw));
			const glm::vec3 requestedStep = forward * forwardStep;
			const float fieldLimit = FIELD_HALF_EXTENT - CHARACTER_FIELD_MARGIN;
			glm::vec3 characterNext = app.characterPose.rootPosition + requestedStep;
			characterNext.x = std::clamp(characterNext.x, -fieldLimit, fieldLimit);
			characterNext.z = std::clamp(characterNext.z, -fieldLimit, fieldLimit);
			const glm::vec3 actualStep = characterNext - app.characterPose.rootPosition;
			app.characterPose.rootPosition = characterNext;

			glm::vec3 enemyNext = app.enemyPosition + actualStep;
			enemyNext.x = std::clamp(enemyNext.x, -fieldLimit, fieldLimit);
			enemyNext.z = std::clamp(enemyNext.z, -fieldLimit, fieldLimit);
			const glm::vec3 enemyStep = enemyNext - app.enemyPosition;
			app.enemyPosition = enemyNext;
			if (animation.thrownSwordPlanted) {
				animation.thrownSwordTarget += enemyStep;
			}
			else if (animation.thrownSwordVisible) {
				animation.thrownSwordStart += enemyStep;
				animation.thrownSwordTarget += enemyStep;
			}
			if (animation.enemyKnockbackMovement.active) {
				animation.enemyKnockbackMovement.targetPosition += enemyStep;
			}
		}
	}

	// 돌진 진행률을 위치 변화로 바꾸고 이동 범위를 필드 안으로 제한한다.
	const auto applyDash = [&app, &animation, previousElapsed](double start, double duration, float distance) {
		const double previousProgress = std::clamp((previousElapsed - start) / duration, 0.0, 1.0);
		const double currentProgress = std::clamp((animation.elapsed - start) / duration, 0.0, 1.0);
		const float step = distance * static_cast<float>(currentProgress - previousProgress);
		if (step <= 0.0f) return;
		const glm::vec3 forward(std::sin(app.characterPose.rootYaw), 0.0f, std::cos(app.characterPose.rootYaw));
		glm::vec3 nextPosition = app.characterPose.rootPosition + forward * step;
		const float fieldLimit = FIELD_HALF_EXTENT - CHARACTER_FIELD_MARGIN;
		nextPosition.x = std::clamp(nextPosition.x, -fieldLimit, fieldLimit);
		nextPosition.z = std::clamp(nextPosition.z, -fieldLimit, fieldLimit);
		app.characterPose.rootPosition = nextPosition;
	};
	if (animation.swordStageAtStart == 3 && skillIndex == 0) {
		applyDash(1.6, 0.45, 6.0f);
	}
	else if (animation.swordStageAtStart == 3 && skillIndex == 2) {
		const double retrievalStart = laevateinnSkill3RetrievalTime();
		const double retrievalDuration = laevateinnSkillFrames()[2].back().duration;
		applyDash(retrievalStart, (retrievalDuration)/2, 10.0f);
	}
	else if (animation.swordStageAtStart == 3 && skillIndex == 4) {
		applyDash(LAEVATEINN_SKILL5_DASH_START, 0.4, 12.0f);
	}
	else if (animation.swordStageAtStart != 3 && skillIndex == 4) {
		// Skill 5's final horizontal kick is a one-second forward dash, not a pose offset.
		applyDash(1.5, 1.0, 10.0f);
	}

	// 검 던지기 프레임에 손 위치에서 검을 분리해 단계별 비행을 시작한다.
	const bool unsealSkill = skillIndex == 5 && animation.swordStageAtStart >= 0
		&& animation.swordStageAtStart <= 2;
	const bool laevateinnThrowSkill = skillIndex == 2 && animation.swordStageAtStart == 3;
	const double swordReleaseTime = laevateinnThrowSkill ? laevateinnSkill3ThrowTime()
		: (animation.swordStageAtStart == 0 ? sealedSkill6ThrowTime() : unsealedSwordReleaseTime());
	if ((unsealSkill || laevateinnThrowSkill) && !animation.swordThrown
		&& previousElapsed < swordReleaseTime && animation.elapsed >= swordReleaseTime) {
		const CharacterPose releasePose = applyPose(app.characterPose,
			poseAt(skillIndex, swordReleaseTime, animation.swordStageAtStart, animation.lungeDuration));
		const glm::vec3 torsoPivot = (releasePose.leftHip + releasePose.rightHip) * 0.5f;
		const glm::mat4 root = glm::translate(glm::mat4(1.0f), releasePose.rootPosition)
			* glm::rotate(glm::mat4(1.0f), releasePose.rootYaw, glm::vec3(0.0f, 1.0f, 0.0f))
			* glm::translate(glm::mat4(1.0f), torsoPivot)
			* glm::rotate(glm::mat4(1.0f), releasePose.torsoRotationZ, glm::vec3(0.0f, 0.0f, 1.0f))
			* glm::rotate(glm::mat4(1.0f), releasePose.torsoRotationY, glm::vec3(0.0f, 1.0f, 0.0f))
			* glm::rotate(glm::mat4(1.0f), releasePose.torsoRotationX, glm::vec3(1.0f, 0.0f, 0.0f))
			* glm::translate(glm::mat4(1.0f), -torsoPivot);
		const glm::vec3 spawnPoint = laevateinnThrowSkill
			? releasePose.leftHandTip
			: glm::vec3(-0.1f, 0.0f, 3.0f);
		animation.thrownSwordStart = transformPoint(root, spawnPoint);
		float flightTime = 0.0f;
		animation.thrownSwordSpinTurns = 0.0f;
		animation.thrownSwordPlanted = false;
		if (laevateinnThrowSkill) {
			if (!animation.laevateinnSkill3TargetLocked) {
				animation.thrownSwordTarget = app.enemyPosition;
				animation.thrownSwordTarget.y = FIELD_Y + 3.0f;
			}
			flightTime = LAEVATEINN_SKILL3_FLIGHT_TIME;
			const glm::vec3 displacement = animation.thrownSwordTarget - animation.thrownSwordStart;
			animation.thrownSwordVelocity = displacement / static_cast<float>(flightTime);
			animation.thrownSwordSpinTurns = 3.0f;
			animation.thrownSwordStage = 3;
		}
		else if (animation.swordStageAtStart == 0) {
			std::random_device randomDevice;
			std::mt19937 generator(randomDevice());
			std::uniform_real_distribution<float> angleDistribution(-3.14159265f, 3.14159265f);
			const float angle = releasePose.rootYaw + angleDistribution(generator);
			const glm::vec3 horizontal(std::sin(angle), 0.0f, std::cos(angle));
			const float dropHeight = std::max(0.0f, animation.thrownSwordStart.y - (FIELD_Y + 1.35f));
			animation.thrownSwordVelocity = horizontal * 3.0f + glm::vec3(0.0f, 3.5f, 0.0f);
			flightTime = (animation.thrownSwordVelocity.y
				+ std::sqrt(animation.thrownSwordVelocity.y * animation.thrownSwordVelocity.y
					+ 2.0f * thrownSwordGravity * dropHeight)) / thrownSwordGravity;
		}
		else {
			const glm::vec3 forward(std::sin(releasePose.rootYaw), 0.0f, std::cos(releasePose.rootYaw));
			animation.thrownSwordVelocity = forward * unsealedSwordForwardSpeed;
			flightTime = unsealedSwordFlightDistance / unsealedSwordForwardSpeed;
		}
		if (!laevateinnThrowSkill) animation.thrownSwordStage = animation.swordStageAtStart;
		animation.thrownSwordDirection = glm::normalize(animation.thrownSwordVelocity);
		animation.thrownSwordElapsed = std::max(0.0, animation.elapsed - swordReleaseTime);
		animation.thrownSwordFlightDuration = flightTime;
		animation.thrownSwordVisible = true;
		animation.swordThrown = true;
		if (unsealSkill) {
			// Throw the previous stage's blade as the equipped sword advances one form.
			app.swordStage = std::min(animation.swordStageAtStart + 1, 3);
			const double recoveryDuration = animation.swordStageAtStart == 0
				? 0.16 : unsealedSwordRecoverySeconds;
			animation.duration = swordReleaseTime + flightTime + recoveryDuration;
		}
	}
	else if (animation.swordThrown && animation.thrownSwordVisible) {
		animation.thrownSwordElapsed += static_cast<double>(deltaTime);
	}

	// 비행 중 검 위치와 방향을 갱신하고 착지·검 박힘을 처리한다.
	if (animation.swordThrown && animation.thrownSwordVisible) {
		const float t = static_cast<float>(animation.thrownSwordElapsed);
		const float gravity = animation.thrownSwordStage == 0 ? thrownSwordGravity : 0.0f;
		const glm::vec3 currentVelocity = animation.thrownSwordVelocity
			+ glm::vec3(0.0f, -gravity * t, 0.0f);
		animation.thrownSwordDirection = glm::normalize(currentVelocity);
		const glm::vec3 position = animation.thrownSwordStart + animation.thrownSwordVelocity * t
			+ glm::vec3(0.0f, -0.5f * gravity * t * t, 0.0f);
		if (animation.swordStageAtStart == 3 && skillIndex == 2) {
			if (animation.thrownSwordElapsed >= animation.thrownSwordFlightDuration) {
				if (!animation.thrownSwordPlanted) {
					animation.thrownSwordPlanted = true;
					if (app.enemyModel.loaded()) {
						const glm::vec2 toCharacter(
							app.characterPose.rootPosition.x - app.enemyPosition.x,
							app.characterPose.rootPosition.z - app.enemyPosition.z);
						if (glm::length(toCharacter) > 1e-5f) {
							app.enemyYaw = std::atan2(toCharacter.x, toCharacter.y);
							app.enemyYawSet = true;
						}
					}
					if ((animation.soundEffectCueMask & 0x200u) == 0) {
						animation.soundEffectCueMask |= 0x200u;
						playSkillSoundEffect(app, L"middlefather_5_1-3.wav", now);
					}
				}
				animation.thrownSwordDirection = swordPlantDirection(app);
			}
			if (animation.elapsed >= laevateinnSkill3RetrievalTime()) animation.thrownSwordVisible = false;
		}
		else if (animation.thrownSwordStage == 0) {
			if (position.y <= FIELD_Y + 1.35f) animation.thrownSwordVisible = false;
		}
		else if (animation.thrownSwordElapsed >= animation.thrownSwordFlightDuration) {
			animation.thrownSwordVisible = false;
		}
	}
	if (animation.elapsed >= animation.duration) app.skillAnimation = {};
}

// 현재 검 투사체의 위치와 회전을 렌더링 변환 행렬로 만든다.
glm::mat4 thrownSkillSwordTransform(const App& app) {
	const SkillAnimationState& animation = app.skillAnimation;
	if (animation.thrownSwordPlanted) {
		// The blade axis lies horizontally in the direction the character is facing.
		const glm::mat4 horizontal = alignPositiveY(animation.thrownSwordDirection);
		return glm::translate(glm::mat4(1.0f), animation.thrownSwordTarget) * horizontal;
	}
	const float t = static_cast<float>(animation.thrownSwordElapsed);
	const float gravity = animation.thrownSwordStage == 0 ? thrownSwordGravity : 0.0f;
	const glm::vec3 position = animation.thrownSwordStart + animation.thrownSwordVelocity * t
		+ glm::vec3(0.0f, -0.5f * gravity * t * t, 0.0f);
	glm::mat4 rotation = alignPositiveY(animation.thrownSwordDirection);
	if (animation.thrownSwordSpinTurns > 0.0f && animation.thrownSwordFlightDuration > 0.0) {
		const float progress = std::clamp(t / static_cast<float>(animation.thrownSwordFlightDuration), 0.0f, 1.0f);
		// Spin around world Y so the sword rotates in the ground-parallel XZ plane.
		const glm::mat4 groundPlaneSpin = glm::rotate(glm::mat4(1.0f),
			progress * animation.thrownSwordSpinTurns * 6.28318530718f,
			glm::vec3(0.0f, 1.0f, 0.0f));
		rotation = groundPlaneSpin * rotation;
	}
	return glm::translate(glm::mat4(1.0f), position) * rotation;
}




