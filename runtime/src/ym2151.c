/*
    Name:        ym2151.c
    Description: YM2151 (OPM) 8-channel 4-operator FM sound chip in C11, matching Aaron Giles's ymfm (MAME 0.289)
                 bit-for-bit
    Version:     0.1.0
    Created:     27-11-2026

    license:BSD-3-Clause
    After Aaron Giles's ymfm (BSD-3-Clause): ymfm.h (roundtrip_fp), ymfm_fm.h, ymfm_fm.ipp (abs_sin_attenuation,
    attenuation_to_volume, attenuation_increment, detune_adjustment, opm_key_code_to_phase_step, fm_operator,
    fm_channel::output_4op, fm_engine_base), ymfm_opm.h and ymfm_opm.cpp (opm_registers, ym2151).
    Verified sample-for-sample against vendored ymfm::ym2151 in tools/reference/ymcheck.cpp.
*/
#include "gunball/ym2151.h"

#include <string.h>

enum {
	EG_DEPRESS = 0,
	EG_ATTACK  = 1,
	EG_DECAY   = 2,
	EG_SUSTAIN = 3,
	EG_RELEASE = 4,
	EG_REVERB  = 5
};

enum {
	KEYON_NORMAL = 0,
	KEYON_CSM    = 2
};

enum {
	STATUS_TIMERA = 0x01,
	STATUS_TIMERB = 0x02,
	STATUS_BUSY   = 0x80
};

#define EG_QUIET 0x380u
#define ALL_CHANNELS 0xffu
#define PHASE_STEP_DYNAMIC 1u
#define OPM_PRESCALE 2u
#define OPM_OPERATORS 32u

static inline uint32_t bits(uint32_t val, int start, int len)
{
	return (val >> start) & ((1u << len) - 1u);
}

static inline uint32_t bit(uint32_t val, int pos)
{
	return (val >> pos) & 1u;
}

static inline int32_t clamp32(int32_t v, int32_t lo, int32_t hi)
{
	return v < lo ? lo : (v > hi ? hi : v);
}

/* --- Tables (ymfm_fm.ipp) ------------------------------------------------------------------------------------ */

static const uint16_t s_sin_table[256] = {
	0x859,0x6c3,0x607,0x58b,0x52e,0x4e4,0x4a6,0x471,0x443,0x41a,0x3f5,0x3d3,0x3b5,0x398,0x37e,0x365,
	0x34e,0x339,0x324,0x311,0x2ff,0x2ed,0x2dc,0x2cd,0x2bd,0x2af,0x2a0,0x293,0x286,0x279,0x26d,0x261,
	0x256,0x24b,0x240,0x236,0x22c,0x222,0x218,0x20f,0x206,0x1fd,0x1f5,0x1ec,0x1e4,0x1dc,0x1d4,0x1cd,
	0x1c5,0x1be,0x1b7,0x1b0,0x1a9,0x1a2,0x19b,0x195,0x18f,0x188,0x182,0x17c,0x177,0x171,0x16b,0x166,
	0x160,0x15b,0x155,0x150,0x14b,0x146,0x141,0x13c,0x137,0x133,0x12e,0x129,0x125,0x121,0x11c,0x118,
	0x114,0x10f,0x10b,0x107,0x103,0x0ff,0x0fb,0x0f8,0x0f4,0x0f0,0x0ec,0x0e9,0x0e5,0x0e2,0x0de,0x0db,
	0x0d7,0x0d4,0x0d1,0x0cd,0x0ca,0x0c7,0x0c4,0x0c1,0x0be,0x0bb,0x0b8,0x0b5,0x0b2,0x0af,0x0ac,0x0a9,
	0x0a7,0x0a4,0x0a1,0x09f,0x09c,0x099,0x097,0x094,0x092,0x08f,0x08d,0x08a,0x088,0x086,0x083,0x081,
	0x07f,0x07d,0x07a,0x078,0x076,0x074,0x072,0x070,0x06e,0x06c,0x06a,0x068,0x066,0x064,0x062,0x060,
	0x05e,0x05c,0x05b,0x059,0x057,0x055,0x053,0x052,0x050,0x04e,0x04d,0x04b,0x04a,0x048,0x046,0x045,
	0x043,0x042,0x040,0x03f,0x03e,0x03c,0x03b,0x039,0x038,0x037,0x035,0x034,0x033,0x031,0x030,0x02f,
	0x02e,0x02d,0x02b,0x02a,0x029,0x028,0x027,0x026,0x025,0x024,0x023,0x022,0x021,0x020,0x01f,0x01e,
	0x01d,0x01c,0x01b,0x01a,0x019,0x018,0x017,0x017,0x016,0x015,0x014,0x014,0x013,0x012,0x011,0x011,
	0x010,0x00f,0x00f,0x00e,0x00d,0x00d,0x00c,0x00c,0x00b,0x00a,0x00a,0x009,0x009,0x008,0x008,0x007,
	0x007,0x007,0x006,0x006,0x005,0x005,0x005,0x004,0x004,0x004,0x003,0x003,0x003,0x002,0x002,0x002,
	0x002,0x001,0x001,0x001,0x001,0x001,0x001,0x001,0x000,0x000,0x000,0x000,0x000,0x000,0x000,0x000
};

#define X(a) (((a) | 0x400) << 2)
static const uint16_t s_power_table[256] = {
	X(0x3fa),X(0x3f5),X(0x3ef),X(0x3ea),X(0x3e4),X(0x3df),X(0x3da),X(0x3d4),
	X(0x3cf),X(0x3c9),X(0x3c4),X(0x3bf),X(0x3b9),X(0x3b4),X(0x3ae),X(0x3a9),
	X(0x3a4),X(0x39f),X(0x399),X(0x394),X(0x38f),X(0x38a),X(0x384),X(0x37f),
	X(0x37a),X(0x375),X(0x370),X(0x36a),X(0x365),X(0x360),X(0x35b),X(0x356),
	X(0x351),X(0x34c),X(0x347),X(0x342),X(0x33d),X(0x338),X(0x333),X(0x32e),
	X(0x329),X(0x324),X(0x31f),X(0x31a),X(0x315),X(0x310),X(0x30b),X(0x306),
	X(0x302),X(0x2fd),X(0x2f8),X(0x2f3),X(0x2ee),X(0x2e9),X(0x2e5),X(0x2e0),
	X(0x2db),X(0x2d6),X(0x2d2),X(0x2cd),X(0x2c8),X(0x2c4),X(0x2bf),X(0x2ba),
	X(0x2b5),X(0x2b1),X(0x2ac),X(0x2a8),X(0x2a3),X(0x29e),X(0x29a),X(0x295),
	X(0x291),X(0x28c),X(0x288),X(0x283),X(0x27f),X(0x27a),X(0x276),X(0x271),
	X(0x26d),X(0x268),X(0x264),X(0x25f),X(0x25b),X(0x257),X(0x252),X(0x24e),
	X(0x249),X(0x245),X(0x241),X(0x23c),X(0x238),X(0x234),X(0x230),X(0x22b),
	X(0x227),X(0x223),X(0x21e),X(0x21a),X(0x216),X(0x212),X(0x20e),X(0x209),
	X(0x205),X(0x201),X(0x1fd),X(0x1f9),X(0x1f5),X(0x1f0),X(0x1ec),X(0x1e8),
	X(0x1e4),X(0x1e0),X(0x1dc),X(0x1d8),X(0x1d4),X(0x1d0),X(0x1cc),X(0x1c8),
	X(0x1c4),X(0x1c0),X(0x1bc),X(0x1b8),X(0x1b4),X(0x1b0),X(0x1ac),X(0x1a8),
	X(0x1a4),X(0x1a0),X(0x19c),X(0x199),X(0x195),X(0x191),X(0x18d),X(0x189),
	X(0x185),X(0x181),X(0x17e),X(0x17a),X(0x176),X(0x172),X(0x16f),X(0x16b),
	X(0x167),X(0x163),X(0x160),X(0x15c),X(0x158),X(0x154),X(0x151),X(0x14d),
	X(0x149),X(0x146),X(0x142),X(0x13e),X(0x13b),X(0x137),X(0x134),X(0x130),
	X(0x12c),X(0x129),X(0x125),X(0x122),X(0x11e),X(0x11b),X(0x117),X(0x114),
	X(0x110),X(0x10c),X(0x109),X(0x106),X(0x102),X(0x0ff),X(0x0fb),X(0x0f8),
	X(0x0f4),X(0x0f1),X(0x0ed),X(0x0ea),X(0x0e7),X(0x0e3),X(0x0e0),X(0x0dc),
	X(0x0d9),X(0x0d6),X(0x0d2),X(0x0cf),X(0x0cc),X(0x0c8),X(0x0c5),X(0x0c2),
	X(0x0be),X(0x0bb),X(0x0b8),X(0x0b5),X(0x0b1),X(0x0ae),X(0x0ab),X(0x0a8),
	X(0x0a4),X(0x0a1),X(0x09e),X(0x09b),X(0x098),X(0x094),X(0x091),X(0x08e),
	X(0x08b),X(0x088),X(0x085),X(0x082),X(0x07e),X(0x07b),X(0x078),X(0x075),
	X(0x072),X(0x06f),X(0x06c),X(0x069),X(0x066),X(0x063),X(0x060),X(0x05d),
	X(0x05a),X(0x057),X(0x054),X(0x051),X(0x04e),X(0x04b),X(0x048),X(0x045),
	X(0x042),X(0x03f),X(0x03c),X(0x039),X(0x036),X(0x033),X(0x030),X(0x02d),
	X(0x02a),X(0x028),X(0x025),X(0x022),X(0x01f),X(0x01c),X(0x019),X(0x016),
	X(0x014),X(0x011),X(0x00e),X(0x00b),X(0x008),X(0x006),X(0x003),X(0x000)
};
#undef X

static const uint32_t s_increment_table[64] = {
	0x00000000, 0x00000000, 0x10101010, 0x10101010,
	0x10101010, 0x10101010, 0x11101110, 0x11101110,
	0x10101010, 0x10111010, 0x11101110, 0x11111110,
	0x10101010, 0x10111010, 0x11101110, 0x11111110,
	0x10101010, 0x10111010, 0x11101110, 0x11111110,
	0x10101010, 0x10111010, 0x11101110, 0x11111110,
	0x10101010, 0x10111010, 0x11101110, 0x11111110,
	0x10101010, 0x10111010, 0x11101110, 0x11111110,
	0x10101010, 0x10111010, 0x11101110, 0x11111110,
	0x10101010, 0x10111010, 0x11101110, 0x11111110,
	0x10101010, 0x10111010, 0x11101110, 0x11111110,
	0x10101010, 0x10111010, 0x11101110, 0x11111110,
	0x11111111, 0x21112111, 0x21212121, 0x22212221,
	0x22222222, 0x42224222, 0x42424242, 0x44424442,
	0x44444444, 0x84448444, 0x84848484, 0x88848884,
	0x88888888, 0x88888888, 0x88888888, 0x88888888
};

static const uint8_t s_detune_table[32][4] = {
	{ 0,  0,  1,  2 },  { 0,  0,  1,  2 },  { 0,  0,  1,  2 },  { 0,  0,  1,  2 },
	{ 0,  1,  2,  2 },  { 0,  1,  2,  3 },  { 0,  1,  2,  3 },  { 0,  1,  2,  3 },
	{ 0,  1,  2,  4 },  { 0,  1,  3,  4 },  { 0,  1,  3,  4 },  { 0,  1,  3,  5 },
	{ 0,  2,  4,  5 },  { 0,  2,  4,  6 },  { 0,  2,  4,  6 },  { 0,  2,  5,  7 },
	{ 0,  2,  5,  8 },  { 0,  3,  6,  8 },  { 0,  3,  6,  9 },  { 0,  3,  7, 10 },
	{ 0,  4,  8, 11 },  { 0,  4,  8, 12 },  { 0,  4,  9, 13 },  { 0,  5, 10, 14 },
	{ 0,  5, 11, 16 },  { 0,  6, 12, 17 },  { 0,  6, 13, 19 },  { 0,  7, 14, 20 },
	{ 0,  8, 16, 22 },  { 0,  8, 16, 22 },  { 0,  8, 16, 22 },  { 0,  8, 16, 22 }
};

static const uint32_t s_phase_step[12 * 64] = {
	41568,41600,41632,41664,41696,41728,41760,41792,41856,41888,41920,41952,42016,42048,42080,42112,
	42176,42208,42240,42272,42304,42336,42368,42400,42464,42496,42528,42560,42624,42656,42688,42720,
	42784,42816,42848,42880,42912,42944,42976,43008,43072,43104,43136,43168,43232,43264,43296,43328,
	43392,43424,43456,43488,43552,43584,43616,43648,43712,43744,43776,43808,43872,43904,43936,43968,
	44032,44064,44096,44128,44192,44224,44256,44288,44352,44384,44416,44448,44512,44544,44576,44608,
	44672,44704,44736,44768,44832,44864,44896,44928,44992,45024,45056,45088,45152,45184,45216,45248,
	45312,45344,45376,45408,45472,45504,45536,45568,45632,45664,45728,45760,45792,45824,45888,45920,
	45984,46016,46048,46080,46144,46176,46208,46240,46304,46336,46368,46400,46464,46496,46528,46560,
	46656,46688,46720,46752,46816,46848,46880,46912,46976,47008,47072,47104,47136,47168,47232,47264,
	47328,47360,47392,47424,47488,47520,47552,47584,47648,47680,47744,47776,47808,47840,47904,47936,
	48032,48064,48096,48128,48192,48224,48288,48320,48384,48416,48448,48480,48544,48576,48640,48672,
	48736,48768,48800,48832,48896,48928,48992,49024,49088,49120,49152,49184,49248,49280,49344,49376,
	49440,49472,49504,49536,49600,49632,49696,49728,49792,49824,49856,49888,49952,49984,50048,50080,
	50144,50176,50208,50240,50304,50336,50400,50432,50496,50528,50560,50592,50656,50688,50752,50784,
	50880,50912,50944,50976,51040,51072,51136,51168,51232,51264,51328,51360,51424,51456,51488,51520,
	51616,51648,51680,51712,51776,51808,51872,51904,51968,52000,52064,52096,52160,52192,52224,52256,
	52384,52416,52448,52480,52544,52576,52640,52672,52736,52768,52832,52864,52928,52960,52992,53024,
	53120,53152,53216,53248,53312,53344,53408,53440,53504,53536,53600,53632,53696,53728,53792,53824,
	53920,53952,54016,54048,54112,54144,54208,54240,54304,54336,54400,54432,54496,54528,54592,54624,
	54688,54720,54784,54816,54880,54912,54976,55008,55072,55104,55168,55200,55264,55296,55360,55392,
	55488,55520,55584,55616,55680,55712,55776,55808,55872,55936,55968,56032,56064,56128,56160,56224,
	56288,56320,56384,56416,56480,56512,56576,56608,56672,56736,56768,56832,56864,56928,56960,57024,
	57120,57152,57216,57248,57312,57376,57408,57472,57536,57568,57632,57664,57728,57792,57824,57888,
	57952,57984,58048,58080,58144,58208,58240,58304,58368,58400,58464,58496,58560,58624,58656,58720,
	58784,58816,58880,58912,58976,59040,59072,59136,59200,59232,59296,59328,59392,59456,59488,59552,
	59648,59680,59744,59776,59840,59904,59936,60000,60064,60128,60160,60224,60288,60320,60384,60416,
	60512,60544,60608,60640,60704,60768,60800,60864,60928,60992,61024,61088,61152,61184,61248,61280,
	61376,61408,61472,61536,61600,61632,61696,61760,61824,61856,61920,61984,62048,62080,62144,62208,
	62272,62304,62368,62432,62496,62528,62592,62656,62720,62752,62816,62880,62944,62976,63040,63104,
	63200,63232,63296,63360,63424,63456,63520,63584,63648,63680,63744,63808,63872,63904,63968,64032,
	64096,64128,64192,64256,64320,64352,64416,64480,64544,64608,64672,64704,64768,64832,64896,64928,
	65024,65056,65120,65184,65248,65312,65376,65408,65504,65536,65600,65664,65728,65792,65856,65888,
	65984,66016,66080,66144,66208,66272,66336,66368,66464,66496,66560,66624,66688,66752,66816,66848,
	66944,66976,67040,67104,67168,67232,67296,67328,67424,67456,67520,67584,67648,67712,67776,67808,
	67904,67936,68000,68064,68128,68192,68256,68288,68384,68448,68512,68544,68640,68672,68736,68800,
	68896,68928,68992,69056,69120,69184,69248,69280,69376,69440,69504,69536,69632,69664,69728,69792,
	69920,69952,70016,70080,70144,70208,70272,70304,70400,70464,70528,70560,70656,70688,70752,70816,
	70912,70976,71040,71104,71136,71232,71264,71360,71424,71488,71552,71616,71648,71744,71776,71872,
	71968,72032,72096,72160,72192,72288,72320,72416,72480,72544,72608,72672,72704,72800,72832,72928,
	72992,73056,73120,73184,73216,73312,73344,73440,73504,73568,73632,73696,73728,73824,73856,73952,
	74080,74144,74208,74272,74304,74400,74432,74528,74592,74656,74720,74784,74816,74912,74944,75040,
	75136,75200,75264,75328,75360,75456,75488,75584,75648,75712,75776,75840,75872,75968,76000,76096,
	76224,76288,76352,76416,76448,76544,76576,76672,76736,76800,76864,76928,77024,77120,77152,77248,
	77344,77408,77472,77536,77568,77664,77696,77792,77856,77920,77984,78048,78144,78240,78272,78368,
	78464,78528,78592,78656,78688,78784,78816,78912,78976,79040,79104,79168,79264,79360,79392,79488,
	79616,79680,79744,79808,79840,79936,79968,80064,80128,80192,80256,80320,80416,80512,80544,80640,
	80768,80832,80896,80960,80992,81088,81120,81216,81280,81344,81408,81472,81568,81664,81696,81792,
	81952,82016,82080,82144,82176,82272,82304,82400,82464,82528,82592,82656,82752,82848,82880,82976
};

static uint16_t s_waveform[0x400];
static int s_wave_ready = 0;

static void ensure_waveform(void)
{
	if (s_wave_ready)
		return;
	s_wave_ready = 1;
	for (uint32_t i = 0; i < 0x400u; i++)
	{
		uint32_t idx = bit(i, 8) ? (~i & 0xffu) : (i & 0xffu);
		s_waveform[i] = (uint16_t)(s_sin_table[idx] | (bit(i, 9) << 15));
	}
}

static inline uint32_t attenuation_to_volume(uint32_t input)
{
	return (uint32_t)(s_power_table[input & 0xffu] >> (input >> 8));
}

static inline uint32_t attenuation_increment(uint32_t rate, uint32_t index)
{
	return bits(s_increment_table[rate], (int)(4u * index), 4);
}

static inline int32_t detune_adjustment(uint32_t detune, uint32_t keycode)
{
	int32_t result = s_detune_table[keycode][detune & 3u];
	return bit(detune, 2) ? -result : result;
}

static inline uint32_t effective_rate(uint32_t rawrate, uint32_t ksr)
{
	if (rawrate == 0)
		return 0;
	const uint32_t r = rawrate + ksr;
	return r > 63u ? 63u : r;
}

/* ymfm::count_leading_zeros(uint32_t) and roundtrip_fp(int32_t) */
static inline int clz32(uint32_t value)
{
	if (value == 0)
		return 32;
	int n = 0;
	if ((value & 0xffff0000u) == 0) { n += 16; value <<= 16; }
	if ((value & 0xff000000u) == 0) { n += 8;  value <<= 8; }
	if ((value & 0xf0000000u) == 0) { n += 4;  value <<= 4; }
	if ((value & 0xc0000000u) == 0) { n += 2;  value <<= 2; }
	if ((value & 0x80000000u) == 0) { n += 1; }
	return n;
}

static inline int32_t roundtrip_fp(int32_t value)
{
	if (value < -32768)
		return -32768;
	if (value > 32767)
		return 32767;
	const uint32_t scanvalue = (uint32_t)(value ^ (value >> 31));
	int exponent = 7 - clz32(scanvalue << 17);
	if (exponent < 1)
		exponent = 1;
	exponent -= 1;
	const int32_t mask = (1 << exponent) - 1;
	return value & ~mask;
}

/* --- OPM register helpers ------------------------------------------------------------------------------------ */

static inline uint32_t reg_byte(const gb_ym2151 *ym, uint32_t off, int start, int count)
{
	return bits(ym->regdata[off], start, count);
}

static inline uint32_t reg_timer_a_val(const gb_ym2151 *ym)
{
	return ((uint32_t)ym->regdata[0x10] << 2) | bits(ym->regdata[0x11], 0, 2);
}

static inline uint32_t reg_ch_block_freq(const gb_ym2151 *ym, uint32_t ch)
{
	return (bits(ym->regdata[0x28 + ch], 0, 7) << 6) | bits(ym->regdata[0x30 + ch], 2, 6);
}

static uint32_t opm_key_code_to_phase_step(uint32_t block_freq, int32_t delta)
{
	uint32_t block = bits(block_freq, 10, 3);
	const uint32_t adjusted_code = bits(block_freq, 6, 4) - bits(block_freq, 8, 2);
	int32_t eff_freq = (int32_t)((adjusted_code << 6) | bits(block_freq, 0, 6)) + delta;

	if ((uint32_t)eff_freq >= 768u)
	{
		if (eff_freq < 0)
		{
			eff_freq += 768;
			if (block-- == 0)
				return s_phase_step[0] >> 7;
		}
		else
		{
			eff_freq -= 768;
			if (eff_freq >= 768)
			{
				block++;
				eff_freq -= 768;
			}
			if (block++ >= 7)
				return s_phase_step[767];
		}
	}
	return s_phase_step[eff_freq] >> (block ^ 7u);
}

static uint32_t compute_phase_step(const gb_ym2151 *ym, const gb_ym2151_op *op, int32_t lfo_raw_pm)
{
	static const int16_t s_detune2_delta[4] = {
		0, (600 * 64 + 50) / 100, (781 * 64 + 50) / 100, (950 * 64 + 50) / 100
	};
	int32_t delta = s_detune2_delta[reg_byte(ym, 0xc0u + op->opoffs, 6, 2)];

	const uint32_t pm_sens = reg_byte(ym, 0x38u + op->choffs, 4, 3);
	if (pm_sens != 0)
	{
		if (pm_sens < 6)
			delta += lfo_raw_pm >> (6 - pm_sens);
		else
			delta += (int32_t)((uint32_t)lfo_raw_pm << (pm_sens - 5));
	}

	uint32_t phase_step = opm_key_code_to_phase_step(op->block_freq, delta);
	phase_step += (uint32_t)op->detune;
	return (phase_step * op->multiple) >> 1;
}

static void cache_operator_data(const gb_ym2151 *ym, gb_ym2151_op *op)
{
	const uint32_t ch = op->choffs;
	const uint32_t o = op->opoffs;
	const uint32_t block_freq = op->block_freq = reg_ch_block_freq(ym, ch);
	const uint32_t keycode = bits(block_freq, 8, 5);

	op->detune = detune_adjustment(reg_byte(ym, 0x40u + o, 4, 3), keycode);
	op->multiple = reg_byte(ym, 0x40u + o, 0, 4) * 2u;
	if (op->multiple == 0)
		op->multiple = 1u;

	const uint32_t pm_depth = reg_byte(ym, 0x1au, 0, 7);
	const uint32_t pm_sens  = reg_byte(ym, 0x38u + ch, 4, 3);
	if (pm_depth == 0 || pm_sens == 0)
		op->phase_step = compute_phase_step(ym, op, 0);
	else
		op->phase_step = PHASE_STEP_DYNAMIC;

	op->total_level = reg_byte(ym, 0x60u + o, 0, 7) << 3;

	uint32_t sl = reg_byte(ym, 0xe0u + o, 4, 4);
	sl |= (sl + 1u) & 0x10u;
	op->eg_sustain = sl << 5;

	const uint32_t ksrval = keycode >> (reg_byte(ym, 0x80u + o, 6, 2) ^ 3u);
	op->eg_rate[EG_ATTACK]  = (uint8_t)effective_rate(reg_byte(ym, 0x80u + o, 0, 5) * 2u, ksrval);
	op->eg_rate[EG_DECAY]   = (uint8_t)effective_rate(reg_byte(ym, 0xa0u + o, 0, 5) * 2u, ksrval);
	op->eg_rate[EG_SUSTAIN] = (uint8_t)effective_rate(reg_byte(ym, 0xc0u + o, 0, 5) * 2u, ksrval);
	op->eg_rate[EG_RELEASE] = (uint8_t)effective_rate(reg_byte(ym, 0xe0u + o, 0, 4) * 4u + 2u, ksrval);
}

/* --- Status / IRQ / Timers ----------------------------------------------------------------------------------- */

static void check_interrupts(gb_ym2151 *ym)
{
	const uint8_t old_state = ym->irq_state;
	ym->irq_state = (uint8_t)((ym->status & ym->irq_mask) != 0);
	if (old_state != ym->irq_state && ym->intf.update_irq)
		ym->intf.update_irq(ym->intf.ctx, ym->irq_state ? 1 : 0);
}

static void set_reset_status(gb_ym2151 *ym, uint8_t set, uint8_t reset)
{
	ym->status = (uint8_t)((ym->status | set) & ~(reset | STATUS_BUSY));
	check_interrupts(ym);
}

static void update_timer(gb_ym2151 *ym, int tnum, uint32_t enable, int32_t delta_clocks)
{
	if (enable && !ym->timer_running[tnum])
	{
		uint32_t period = (tnum == 0)
			? (1024u - reg_timer_a_val(ym))
			: (16u * (256u - (uint32_t)ym->regdata[0x12]));
		period = (uint32_t)((int32_t)period + delta_clocks);
		if (ym->intf.set_timer)
			ym->intf.set_timer(ym->intf.ctx, tnum, (int32_t)(period * OPM_OPERATORS * OPM_PRESCALE));
		ym->timer_running[tnum] = 1;
	}
	else if (!enable)
	{
		if (ym->intf.set_timer)
			ym->intf.set_timer(ym->intf.ctx, tnum, -1);
		ym->timer_running[tnum] = 0;
	}
}

static void op_keyonoff(gb_ym2151_op *op, uint32_t on, int type)
{
	op->keyon_live = (uint8_t)((op->keyon_live & ~(1u << type)) | ((on & 1u) << type));
}

static void ch_keyonoff(gb_ym2151 *ym, uint32_t chnum, uint32_t states, int type)
{
	const gb_ym2151_ch *ch = &ym->ch[chnum];
	for (int i = 0; i < 4; i++)
		op_keyonoff(&ym->op[ch->op_idx[i]], bit(states, i), type);
}

void gb_ym2151_timer_expired(gb_ym2151 *ym, int tnum)
{
	if (tnum == 0 && bit(ym->regdata[0x14], 2))
		set_reset_status(ym, STATUS_TIMERA, 0);
	else if (tnum == 1 && bit(ym->regdata[0x14], 3))
		set_reset_status(ym, STATUS_TIMERB, 0);

	if (tnum == 0 && bit(ym->regdata[0x14], 7))
	{
		for (uint32_t c = 0; c < 8; c++)
		{
			ch_keyonoff(ym, c, 0xfu, KEYON_CSM);
			ym->modified_channels |= (1u << c);
		}
	}

	ym->timer_running[tnum] = 0;
	update_timer(ym, tnum, 1u, 0);
}

/* --- Init / Reset / Read / Write ----------------------------------------------------------------------------- */

void gb_ym2151_init(gb_ym2151 *ym, const gb_ym2151_intf *intf)
{
	ensure_waveform();
	memset(ym, 0, sizeof(*ym));
	if (intf)
		ym->intf = *intf;

	/* LFO waveforms (ymfm_opm.cpp lines 59-78) */
	for (uint32_t i = 0; i < 256u; i++)
	{
		uint8_t am, pm;
		/* 0: sawtooth */
		am = (uint8_t)(i ^ 0xffu);
		pm = (uint8_t)i;
		ym->lfo_waveform[0][i] = (int16_t)(am | ((uint16_t)pm << 8));
		/* 1: square */
		am = bit(i, 7) ? 0u : 0xffu;
		pm = (uint8_t)(am ^ 0x80u);
		ym->lfo_waveform[1][i] = (int16_t)(am | ((uint16_t)pm << 8));
		/* 2: triangle */
		am = bit(i, 7) ? (uint8_t)(i << 1) : (uint8_t)((i ^ 0xffu) << 1);
		pm = bit(i, 6) ? am : (uint8_t)(~am);
		ym->lfo_waveform[2][i] = (int16_t)(am | ((uint16_t)pm << 8));
		/* 3: noise (filled dynamically) */
		ym->lfo_waveform[3][i] = 0;
	}

	/* Fixed OPM operator mapping: channel c -> ops (c, c+16, c+8, c+24) */
	for (uint32_t c = 0; c < 8; c++)
	{
		ym->ch[c].choffs = c;
		ym->ch[c].op_idx[0] = (uint8_t)(c + 0);
		ym->ch[c].op_idx[1] = (uint8_t)(c + 16);
		ym->ch[c].op_idx[2] = (uint8_t)(c + 8);
		ym->ch[c].op_idx[3] = (uint8_t)(c + 24);
		for (int i = 0; i < 4; i++)
		{
			gb_ym2151_op *op = &ym->op[ym->ch[c].op_idx[i]];
			op->choffs = c;
			op->opoffs = ym->ch[c].op_idx[i];
		}
	}

	ym->noise_lfsr = 1u;
	ym->irq_mask = STATUS_TIMERA | STATUS_TIMERB;
	ym->active_channels = ALL_CHANNELS;
	ym->modified_channels = ALL_CHANNELS;
	gb_ym2151_reset(ym);
}

static void write_mode(gb_ym2151 *ym, uint8_t data)
{
	ym->modified_channels = ALL_CHANNELS;
	ym->regdata[0x14] = data;

	uint8_t reset_mask = 0;
	if (bit(data, 5)) reset_mask |= STATUS_TIMERB;
	if (bit(data, 4)) reset_mask |= STATUS_TIMERA;
	set_reset_status(ym, 0, reset_mask);

	update_timer(ym, 1, bit(data, 1), -(int32_t)(ym->total_clocks & 15u));
	update_timer(ym, 0, bit(data, 0), 0);
}

void gb_ym2151_reset(gb_ym2151 *ym)
{
	set_reset_status(ym, 0, 0xffu);
	memset(ym->regdata, 0, sizeof(ym->regdata));
	for (int c = 0; c < 8; c++)
		ym->regdata[0x20 + c] = 0xc0u; /* both outputs enabled by default */

	write_mode(ym, 0);

	for (int c = 0; c < 8; c++)
	{
		ym->ch[c].feedback[0] = 0;
		ym->ch[c].feedback[1] = 0;
		ym->ch[c].feedback_in = 0;
	}
	for (int o = 0; o < 32; o++)
	{
		ym->op[o].phase = 0;
		ym->op[o].env_attenuation = 0x3ffu;
		ym->op[o].env_state = EG_RELEASE;
		ym->op[o].key_state = 0;
		ym->op[o].keyon_live = 0;
	}
	ym->modified_channels = ALL_CHANNELS;
}

uint8_t gb_ym2151_read_status(gb_ym2151 *ym)
{
	uint8_t result = ym->status & (uint8_t)~STATUS_BUSY;
	if (ym->intf.is_busy && ym->intf.is_busy(ym->intf.ctx))
		result |= STATUS_BUSY;
	return result;
}

uint8_t gb_ym2151_read(gb_ym2151 *ym, uint32_t offset)
{
	if ((offset & 1u) == 1u)
		return gb_ym2151_read_status(ym);
	return 0xffu;
}

void gb_ym2151_write(gb_ym2151 *ym, uint32_t offset, uint8_t data)
{
	if ((offset & 1u) == 0u)
	{
		ym->address = data;
		return;
	}

	const uint8_t reg = ym->address;
	if (reg == 0x14u)
	{
		write_mode(ym, data);
	}
	else
	{
		ym->modified_channels = ALL_CHANNELS;
		if (reg == 0x19u)
			ym->regdata[0x19u + bit(data, 7)] = data;
		else if (reg != 0x1au)
			ym->regdata[reg] = data;

		if (reg == 0x08u)
			ch_keyonoff(ym, bits(data, 0, 3), bits(data, 3, 4), KEYON_NORMAL);
	}

	if (reg == 0x1bu && ym->intf.write_ct)
		ym->intf.write_ct(ym->intf.ctx, (uint8_t)(data >> 6));

	if (ym->intf.set_busy)
		ym->intf.set_busy(ym->intf.ctx, 32u * OPM_PRESCALE);
}

/* --- Clocking and synthesis ---------------------------------------------------------------------------------- */

static int32_t clock_noise_and_lfo(gb_ym2151 *ym)
{
	const uint32_t freq = bits(ym->regdata[0x0f], 0, 5) ^ 0x1fu;
	for (int rep = 0; rep < 2; rep++)
	{
		ym->noise_lfsr <<= 1;
		ym->noise_lfsr |= bit(ym->noise_lfsr, 17) ^ bit(ym->noise_lfsr, 14) ^ 1u;
		if (ym->noise_counter++ >= freq)
		{
			ym->noise_counter = 0;
			ym->noise_state = (uint8_t)bit(ym->noise_lfsr, 17);
		}
	}

	const uint32_t rate = ym->regdata[0x18];
	ym->lfo_counter += (0x10u | bits(rate, 0, 4)) << bits(rate, 4, 4);
	if (bit(ym->regdata[0x01], 1))
		ym->lfo_counter = 0;

	const uint32_t lfo = bits(ym->lfo_counter, 22, 8);
	const uint32_t lfo_noise = bits(ym->noise_lfsr, 17, 8);
	ym->lfo_waveform[3][(lfo + 1u) & 0xffu] = (int16_t)(lfo_noise | (lfo_noise << 8));

	const int32_t ampm = ym->lfo_waveform[bits(ym->regdata[0x1b], 0, 2)][lfo];
	ym->lfo_am = (uint8_t)(((ampm & 0xff) * (int32_t)bits(ym->regdata[0x19], 0, 7)) >> 7);
	return ((ampm >> 8) * (int32_t)bits(ym->regdata[0x1a], 0, 7)) >> 7;
}

static inline uint32_t lfo_am_offset(const gb_ym2151 *ym, uint32_t choffs)
{
	const uint32_t sens = reg_byte(ym, 0x38u + choffs, 0, 2);
	return sens ? ((uint32_t)ym->lfo_am << (sens - 1u)) : 0u;
}

static int op_prepare(const gb_ym2151 *ym, gb_ym2151_op *op)
{
	cache_operator_data(ym, op);

	const uint8_t keystate = (op->keyon_live != 0) ? 1u : 0u;
	if ((keystate ^ op->key_state) != 0)
	{
		op->key_state = keystate;
		if (keystate)
		{
			if (op->env_state != EG_ATTACK)
			{
				op->env_state = EG_ATTACK;
				op->phase = 0;
				if (op->eg_rate[EG_ATTACK] >= 62)
					op->env_attenuation = 0;
			}
		}
		else if (op->env_state < EG_RELEASE)
		{
			op->env_state = EG_RELEASE;
		}
	}
	op->keyon_live &= (uint8_t)~(1u << KEYON_CSM);

	return (op->env_state != EG_RELEASE || op->env_attenuation < EG_QUIET);
}

static void op_clock(const gb_ym2151 *ym, gb_ym2151_op *op, uint32_t env_counter, int32_t lfo_raw_pm)
{
	if ((env_counter & 3u) == 0u)
	{
		uint32_t ec = env_counter >> 2;
		if (op->env_state == EG_ATTACK && op->env_attenuation == 0)
			op->env_state = EG_DECAY;
		if (op->env_state == EG_DECAY && op->env_attenuation >= op->eg_sustain)
			op->env_state = EG_SUSTAIN;

		const uint32_t rate = op->eg_rate[op->env_state];
		const uint32_t rate_shift = rate >> 2;
		ec <<= rate_shift;
		if ((ec & 0x7ffu) == 0u)
		{
			const uint32_t rel = bits(ec, (rate_shift <= 11u) ? 11 : (int)rate_shift, 3);
			const uint32_t inc = attenuation_increment(rate, rel);
			if (op->env_state == EG_ATTACK)
			{
				if (rate < 62u)
					op->env_attenuation = (uint16_t)(op->env_attenuation
						+ (((uint32_t)(~(int32_t)op->env_attenuation) * inc) >> 4));
			}
			else
			{
				op->env_attenuation = (uint16_t)(op->env_attenuation + inc);
				if (op->env_attenuation >= 0x400u)
					op->env_attenuation = 0x3ffu;
			}
		}
	}

	uint32_t step = op->phase_step;
	if (step == PHASE_STEP_DYNAMIC)
		step = compute_phase_step(ym, op, lfo_raw_pm);
	op->phase += step;
}

static inline uint32_t op_env_attenuation(const gb_ym2151 *ym, const gb_ym2151_op *op, uint32_t am_offset)
{
	uint32_t result = op->env_attenuation;
	if (bit(ym->regdata[0xa0u + op->opoffs], 7))
		result += am_offset;
	result += op->total_level;
	return result > 0x3ffu ? 0x3ffu : result;
}

static inline int32_t op_compute_volume(const gb_ym2151 *ym, const gb_ym2151_op *op, uint32_t phase, uint32_t am_offset)
{
	if (op->env_attenuation > EG_QUIET)
		return 0;
	const uint32_t sin_att = s_waveform[phase & 0x3ffu];
	const uint32_t env_att = op_env_attenuation(ym, op, am_offset) << 2;
	const int32_t res = (int32_t)attenuation_to_volume((sin_att & 0x7fffu) + env_att);
	return bit(sin_att, 15) ? -res : res;
}

static inline int32_t op_compute_noise_volume(const gb_ym2151 *ym, const gb_ym2151_op *op, uint32_t am_offset)
{
	const int32_t res = (int32_t)((op_env_attenuation(ym, op, am_offset) ^ 0x3ffu) << 1);
	return (ym->noise_state & 1u) ? -res : res;
}

static void ch_output_4op(gb_ym2151 *ym, uint32_t c, int32_t out[2])
{
	#define ALG(op2in, op3in, op4in, op1out, op2out, op3out) \
		((op2in) | ((op3in) << 1) | ((op4in) << 4) | ((op1out) << 7) | ((op2out) << 8) | ((op3out) << 9))
	static const uint16_t s_alg[8] = {
		ALG(1,2,3, 0,0,0),
		ALG(0,5,3, 0,0,0),
		ALG(0,2,6, 0,0,0),
		ALG(1,0,7, 0,0,0),
		ALG(1,0,3, 0,1,0),
		ALG(1,1,1, 0,1,1),
		ALG(1,0,0, 0,1,1),
		ALG(0,0,0, 1,1,1)
	};
	#undef ALG

	gb_ym2151_ch *ch = &ym->ch[c];
	const gb_ym2151_op *op0 = &ym->op[ch->op_idx[0]];
	const gb_ym2151_op *op1 = &ym->op[ch->op_idx[1]];
	const gb_ym2151_op *op2 = &ym->op[ch->op_idx[2]];
	const gb_ym2151_op *op3 = &ym->op[ch->op_idx[3]];

	const uint32_t am_offset = lfo_am_offset(ym, c);
	const uint32_t fb = reg_byte(ym, 0x20u + c, 3, 3);
	int32_t opmod = fb ? ((ch->feedback[0] + ch->feedback[1]) >> (10 - fb)) : 0;

	const int32_t op1val = op_compute_volume(ym, op0, (op0->phase >> 10) + (uint32_t)opmod, am_offset);
	ch->feedback_in = (int16_t)op1val;

	const uint32_t pan = reg_byte(ym, 0x20u + c, 6, 2);
	if (pan == 0)
		return;

	const uint32_t alg = s_alg[reg_byte(ym, 0x20u + c, 0, 3)];
	int16_t opout[8];
	opout[0] = 0;
	opout[1] = (int16_t)op1val;

	opmod = opout[bits(alg, 0, 1)] >> 1;
	opout[2] = (int16_t)op_compute_volume(ym, op1, (op1->phase >> 10) + (uint32_t)opmod, am_offset);
	opout[5] = (int16_t)(opout[1] + opout[2]);

	opmod = opout[bits(alg, 1, 3)] >> 1;
	opout[3] = (int16_t)op_compute_volume(ym, op2, (op2->phase >> 10) + (uint32_t)opmod, am_offset);
	opout[6] = (int16_t)(opout[1] + opout[3]);
	opout[7] = (int16_t)(opout[2] + opout[3]);

	int32_t result;
	if (bit(ym->regdata[0x0f], 7) && c == 7)
		result = op_compute_noise_volume(ym, op3, am_offset);
	else
	{
		opmod = opout[bits(alg, 4, 3)] >> 1;
		result = op_compute_volume(ym, op3, (op3->phase >> 10) + (uint32_t)opmod, am_offset);
	}

	if (bit(alg, 7)) result = clamp32(result + opout[1], -32768, 32767);
	if (bit(alg, 8)) result = clamp32(result + opout[2], -32768, 32767);
	if (bit(alg, 9)) result = clamp32(result + opout[3], -32768, 32767);

	if (pan & 1u) out[0] += result;
	if (pan & 2u) out[1] += result;
}

void gb_ym2151_generate(gb_ym2151 *ym, int32_t out[2])
{
	ym->total_clocks++;

	if (ym->modified_channels != 0 || ym->prepare_count++ >= 4096u)
	{
		ym->active_channels = 0;
		for (uint32_t c = 0; c < 8; c++)
		{
			int active = 0;
			for (int i = 0; i < 4; i++)
				if (op_prepare(ym, &ym->op[ym->ch[c].op_idx[i]]))
					active = 1;
			if (active)
				ym->active_channels |= (1u << c);
		}
		ym->modified_channels = 0;
		ym->prepare_count = 0;
	}

	/* EG_CLOCK_DIVIDER == 3 (ymfm_fm.ipp line 1308) */
	if ((++ym->env_counter & 3u) == 3u)
		ym->env_counter += 1u;

	const int32_t lfo_raw_pm = clock_noise_and_lfo(ym);

	for (uint32_t c = 0; c < 8; c++)
	{
		gb_ym2151_ch *ch = &ym->ch[c];
		ch->feedback[0] = ch->feedback[1];
		ch->feedback[1] = ch->feedback_in;
		for (int i = 0; i < 4; i++)
			op_clock(ym, &ym->op[ch->op_idx[i]], ym->env_counter, lfo_raw_pm);
	}

	out[0] = 0;
	out[1] = 0;
	for (uint32_t c = 0; c < 8; c++)
		if (ym->active_channels & (1u << c))
			ch_output_4op(ym, c, out);

	out[0] = roundtrip_fp(out[0]);
	out[1] = roundtrip_fp(out[1]);
}
