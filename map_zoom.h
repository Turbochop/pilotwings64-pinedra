// The two zoom branches of map3dHandler are the only callers. Keep the
// game's own time step, island scale, movement sounds, limits and reset.
// look_y has already passed through look_vector's radial dead zone. The
// physical C directions in map_input also set look_y to -1 or +1.
float map_zoom_strength(int direction, unsigned button) {
    // demoButtonCheck reads sDemoMode at 8034fad0 in the US guest.
    // Recorded inputs contain only button bits. Do not mix in a live pad.
    if (!analogue_camera || W(0x8034fad0u) == 2 || look_y == 0.0f)
        return button ? 1.0f : 0.0f;

    return clamp(direction * look_y, 0.0f, 1.0f);
}
