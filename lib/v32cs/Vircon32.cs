// Vircon32.cs -- the console itself: video, gamepads, sound, time and the V32SYNTH player.
// Most members are v32cc's own functions (video.h, input.h, audio.h, time.h) under C#
// names; colors are ints in the console's 0xAABBGGRR form.

namespace Vircon32
{
    /// A song, sound effect or instrument from a #tone file (see V32SYNTH.md).
    public struct Tone { }

    public static class Color
    {
        public const int Black = 0xFF000000;
        public const int White = 0xFFFFFFFF;
        public const int Gray = 0xFF808080;
        public const int Red = 0xFF0000FF;
        public const int Green = 0xFF00FF00;
        public const int Blue = 0xFFFF0000;
        public const int Yellow = 0xFF00FFFF;
        public const int Cyan = 0xFFFFFF00;
        public const int Magenta = 0xFFFF00FF;
        public const int Orange = 0xFF0080FF;
        public const int Brown = 0xFF004080;
        public const int Transparent = 0x00000000;
        [Native("make_color_rgb")] public static extern int RGB(int r, int g, int b);
        [Native("make_color_rgba")] public static extern int RGBA(int r, int g, int b, int a);
        [Native("make_gray")] public static extern int GrayLevel(int brightness);
    }

    public enum Blending { Alpha = 0x20, Add = 0x21, Subtract = 0x22 }

    public static class Video
    {
        public const int ScreenWidth = 640;
        public const int ScreenHeight = 360;
        /// The BIOS texture (its font): -1.
        public const int BiosTexture = -1;
        [Native("clear_screen")] public static extern void ClearScreen(int color);
        [Native("select_texture")] public static extern void SelectTexture(int texture);
        [Native("select_region")] public static extern void SelectRegion(int region);
        [Native("define_region")] public static extern void DefineRegion(int minX, int minY, int maxX, int maxY, int hotspotX, int hotspotY);
        [Native("define_region_topleft")] public static extern void DefineRegionTopLeft(int minX, int minY, int maxX, int maxY);
        [Native("define_region_center")] public static extern void DefineRegionCenter(int minX, int minY, int maxX, int maxY);
        /// Regions in a grid, numbered from firstRegion, row by row: the first one's corners and
        /// hotspot, how many across and down, and the pixels between them.
        [Native("define_region_matrix")] public static extern void DefineRegionMatrix(int firstRegion, int minX, int minY, int maxX, int maxY, int hotspotX, int hotspotY, int across, int down, int gap);
        [Native("set_multiply_color")] public static extern void SetMultiplyColor(int color);
        [Native("set_drawing_point")] public static extern void SetDrawingPoint(int x, int y);
        [Native("set_drawing_scale")] public static extern void SetDrawingScale(float scaleX, float scaleY);
        [Native("set_drawing_angle")] public static extern void SetDrawingAngle(float angle);
        [Native("cs_set_blending")] public static extern void SetBlendingMode(Blending mode);
        [Native("draw_region")] public static extern void DrawRegion();
        [Native("draw_region_at")] public static extern void DrawRegionAt(int x, int y);
        [Native("draw_region_zoomed_at")] public static extern void DrawRegionZoomedAt(int x, int y);
        [Native("draw_region_rotated_at")] public static extern void DrawRegionRotatedAt(int x, int y);
        [Native("draw_region_rotozoomed_at")] public static extern void DrawRegionRotozoomedAt(int x, int y);
        /// A layer of tiles, only what the screen shows: each cell of the map (columns wide) is a
        /// region of the selected texture, or negative for nothing. The map's point (cameraX,
        /// cameraY) comes to the screen's top left corner. Much faster than a loop of DrawRegionAt.
        [Native("cs_video_tiles")] public static extern void DrawTiles(int[] map, int columns, int cameraX, int cameraY, int tileWidth, int tileHeight);
        /// Text in the BIOS font at a pixel position (10x20 cells).
        [Native("cs_video_print"), Borrow] public static extern void Print(int x, int y, string text);
        /// A filled rectangle in a color.
        [Native("cs_video_rect")] public static extern void FillRect(int x, int y, int width, int height, int color);
    }

    public enum Button { Left, Right, Up, Down, A, B, X, Y, L, R, Start }

    public static class Gamepad
    {
        [Native("select_gamepad")] public static extern void Select(int port);
        [Native("cs_pad_connected")] public static extern bool IsConnected();
        /// Frames held (> 0), or frames since it was let go (<= 0).
        [Native("gamepad_left")] public static extern int Left();
        [Native("gamepad_right")] public static extern int Right();
        [Native("gamepad_up")] public static extern int Up();
        [Native("gamepad_down")] public static extern int Down();
        [Native("gamepad_button_a")] public static extern int ButtonA();
        [Native("gamepad_button_b")] public static extern int ButtonB();
        [Native("gamepad_button_x")] public static extern int ButtonX();
        [Native("gamepad_button_y")] public static extern int ButtonY();
        [Native("gamepad_button_l")] public static extern int ButtonL();
        [Native("gamepad_button_r")] public static extern int ButtonR();
        [Native("gamepad_button_start")] public static extern int ButtonStart();
        /// Held now, on the selected gamepad.
        [Native("cs_pad_held")] public static extern bool IsHeld(Button b);
        /// Went down this frame.
        [Native("cs_pad_pressed")] public static extern bool IsPressed(Button b);
        /// Came up this frame.
        [Native("cs_pad_released")] public static extern bool IsReleased(Button b);
    }

    public static class Audio
    {
        /// The BIOS sound: -1.
        public const int BiosSound = -1;
        [Native("select_sound")] public static extern void SelectSound(int sound);
        [Native("select_channel")] public static extern void SelectChannel(int channel);
        [Native("cs_set_sound_loop")] public static extern void SetSoundLoop(bool loop);
        [Native("set_channel_volume")] public static extern void SetChannelVolume(float volume);
        [Native("set_channel_speed")] public static extern void SetChannelSpeed(float speed);
        [Native("set_global_volume")] public static extern void SetGlobalVolume(float volume);
        /// Plays a sound on the first free channel; returns the channel.
        [Native("play_sound")] public static extern int PlaySound(int sound);
        [Native("play_sound_in_channel")] public static extern void PlaySoundInChannel(int sound, int channel);
        [Native("stop_channel")] public static extern void StopChannel(int channel);
        [Native("pause_channel")] public static extern void PauseChannel(int channel);
        [Native("play_channel")] public static extern void ResumeChannel(int channel);
        [Native("stop_all_channels")] public static extern void StopAll();
        [Native("cs_channel_playing")] public static extern bool IsPlaying(int channel);
    }

    public static class Time
    {
        /// Shows the frame (and the console's text) and waits for the next one, 1/60 s.
        [Native("cs_end_frame")] public static extern void EndFrame();
        [Native("cs_wait_frames")] public static extern void Wait(int frames);
        [Native("get_frame_counter")] public static extern int FrameCounter();
        [Native("get_cycle_counter")] public static extern int CycleCounter();
        [Native("cs_time_seed")] public static extern int Seed();
    }

    /// The V32SYNTH player, for #tone files: channels 4..15, so play sounds on 0..3.
    public static class Synth
    {
        [Native("cs_synth_play")] public static extern void Play(Tone song);
        [Native("cs_synth_sfx")] public static extern void Sfx(Tone sfx);
        [Native("cs_synth_stop")] public static extern void Stop(Tone cue);
        [Native("cs_synth_stop_music")] public static extern void StopMusic();
        [Native("cs_synth_playing")] public static extern bool IsPlaying(Tone cue);
        [Native("cs_synth_music_playing")] public static extern bool IsMusicPlaying();
        [Native("cs_synth_note")] public static extern void Note(int voice, Tone instrument, int note, int frames, int volume);
        /// Master volume, 0 (silent) to 15 (full, the start); VolumeMusic is the music voices' own
        /// level and VolumeSfx the effects'.
        [Native("cs_synth_volume")] public static extern void Volume(int level);
        [Native("cs_synth_volume_music")] public static extern void VolumeMusic(int level);
        [Native("cs_synth_volume_sfx")] public static extern void VolumeSfx(int level);
        [Native("cs_synth_volume_voice")] public static extern void VolumeVoice(int voice, int level);
    }

    /// What is in the memory card slot.
    public enum CardState { None, Ready, Blank, Foreign }

    /// Why the last Save, SaveText, Load or LoadText failed: no card; another game's card; a name that is empty or
    /// too long; no room, or 16 files already; too little RAM for the file; what was written was not there when it
    /// was read back; no such file (Load).
    public enum CardError { None, NoCard, Foreign, BadName, Full, NoMemory, NotKept, NoFile }

    /// The memory card: up to 16 files of the game's own, each named with 1 to 24 characters,
    /// on a card signed with the program's #saveid (else its #title, else its file name). A
    /// card of another game is never written. Nothing here throws: a missing card or file
    /// gives false or null.
    public static class MemoryCard
    {
        [Native("cs_card_connected")] public static extern bool IsConnected();
        [Native("cs_card_state")] public static extern CardState State();
        /// The reason when the last Save or Load gave false or null.
        [Native("cs_card_error")] public static extern CardError Error();
        [Native("cs_card_free")] public static extern int FreeWords();
        [Native("cs_card_exists"), Borrow] public static extern bool Exists(string name);
        [Native("cs_card_delete"), Borrow] public static extern bool Delete(string name);
        [Native("cs_card_save"), Borrow] public static extern bool Save(string name, int[] data);
        [Native("cs_card_load"), Borrow] public static extern int[] Load(string name);
        [Native("cs_card_savetext"), Borrow] public static extern bool SaveText(string name, string text);
        [Native("cs_card_loadtext"), Borrow] public static extern string LoadText(string name);
    }
}
