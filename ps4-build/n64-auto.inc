static void *rdram_ptr;
static uintptr_t rdram_offset;
static unsigned rdram_size;
static unsigned active_upscaling = 1;

// Automatic resolution. It begins at 2x, goes up when the graphics chip has
// time to spare, and down when the game is too slow because of it. A step
// that turned out too slow is not tried again.
struct Automatic
{
	unsigned level = 2;
	unsigned limit = 4;
	unsigned frames = 0;
	unsigned slow = 0;
	unsigned spare = 0;
	uint64_t elapsed = 0;
	uint64_t last = 0;
};
static Automatic automatic;

static bool create_frontend();

static void update_automatic()
{
	const uint64_t now = now_us();
	const uint64_t delta = now - automatic.last;
	const bool first = automatic.last == 0;
	automatic.last = now;

	// Menu, loading or a new shader: not the speed of the game.
	if (first || delta > 250000)
	{
		automatic.frames = 0;
		automatic.elapsed = 0;
		gpu_wait_us = 0;
		return;
	}

	automatic.elapsed += delta;
	if (++automatic.frames < 60)
		return;

	// PAL has 625 lines and 50 fields, NTSC 525 and 60.
	const bool pal = (*GET_GFX_INFO(VI_V_SYNC_REG) & 0x3ff) > 550;
	const uint64_t expected = 60 * uint64_t(pal ? 20000 : 16683);
	const bool too_slow = automatic.elapsed > expected + expected / 14;

	if (too_slow && gpu_wait_us > automatic.elapsed * 3 / 10)
		automatic.slow++;
	else
		automatic.slow = 0;

	// 2x to 4x is up to four times the work.
	if (!too_slow && gpu_wait_us < expected / 8)
		automatic.spare++;
	else
		automatic.spare = 0;

	if (automatic.slow >= 3 && automatic.level > 1)
	{
		automatic.level /= 2;
		automatic.limit = automatic.level;
		automatic.slow = 0;
	}
	else if (automatic.spare >= 5 && automatic.level < automatic.limit)
	{
		automatic.level *= 2;
		automatic.spare = 0;
	}

	automatic.frames = 0;
	automatic.elapsed = 0;
	gpu_wait_us = 0;
}

// Between two frames: applies a new resolution. The picture is in the
// console's memory, so a new renderer can go on from there.
static void update_resolution()
{
	if (!upscaling)
		update_automatic();

	const unsigned wanted = upscaling ? upscaling : automatic.level;
	if (wanted == active_upscaling)
		return;

	log_cb(RETRO_LOG_INFO, "paraLLEl-RDP: resolution %ux -> %ux.\n", active_upscaling, wanted);
	const unsigned previous = active_upscaling;
	frontend.reset();
	device->wait_idle();
	active_upscaling = wanted;
	if (!create_frontend() && wanted > 1)
	{
		// Not enough memory, most likely.
		active_upscaling = previous;
		automatic.level = automatic.limit = previous;
		if (upscaling)
			upscaling = previous;
		create_frontend();
	}
	automatic.last = 0;
}
