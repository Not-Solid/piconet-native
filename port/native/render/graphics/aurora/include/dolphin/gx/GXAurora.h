#ifndef DOLPHIN_GXAURORA_H
#define DOLPHIN_GXAURORA_H

#include <dolphin/types.h>
#include <dolphin/gx/GXEnum.h>

#if __cplusplus
extern "C" {
#endif

//
// Subcommands for GX_AURORA.
//

/**
 * Sets the actual render viewport in native framebuffer coordinates.
 * Must be followed by six f32 values: left, top, width, height, nearz, farz.
 */
#define GX_AURORA_LOAD_VIEWPORT_RENDER 0x0001

/**
 * Sets the actual render scissor in native framebuffer coordinates.
 * Must be followed by four u32 values: left, top, width, height.
 */
#define GX_AURORA_LOAD_SCISSOR_RENDER 0x0002

/**
 * Loads a full 4x4 projection matrix, bypassing GXSetProjection's 6-parameter
 * hardware encoding. Must be followed by sixteen f32 values in row-major order.
 */
#define GX_AURORA_LOAD_PROJECTION_FULL 0x0003

/**
 * Aurora equivalent of CP_REG_ARRAYBASE_ID: sets the base address and size of a vertex array.
 * This command must be followed by a 64-bit memory address, 32-bit size, and 1-byte little-endian flag.
 * The index of the vertex array is given by the lowest 4 bits of the command ID,
 * e.g. writing GX_AURORA_LOAD_ARRAYBASE + 5 will set the vertex array for the sixth vertex attribute.
 * To set strides, use the normal CP_REG_ARRAYSTRIDE_ID register.
 */
#define GX_AURORA_LOAD_ARRAYBASE 0x0010

/**
 * Pushes a debug group to the backend graphics API. These may show in debugging tools such as RenderDoc.
 * Must be followed by a u16 string length and that many UTF-8 characters (no null terminator required).
 * It is considered an error to have unpopped debug groups at the end of the frame. They will be automatically cleared.
 */
#define GX_AURORA_DEBUG_GROUP_PUSH 0x0020

/**
 * Pops a previously pushed debug group.
 * Followed by nothing.
 */
#define GX_AURORA_DEBUG_GROUP_POP 0x0021

/**
 * Sends a debug marker to the backend graphics API.
 * Must be followed by a u16 string length and that many UTF-8 characters (no null terminator required).
 */
#define GX_AURORA_DEBUG_MARKER_INSERT 0x0022

/**
 * A texture map's texels in host memory (Aurora's own GXLoadTexObj; in a raw stream, aurora-present's, the host's own
 * textures: AURORA_FEATURE_HOST_COPIES says the library reads it so). Followed by a u8 texture map, a u64 host address
 * of the texels (GX's tiled bytes, as main memory would hold them), u32 width, height, format (GXTexFmt), TLUT name,
 * a u8 (1: mipmapped), a u32 texture object number and a u32 version of its texels. Sent after the map's BP registers
 * (they set its sampling: wrap, filter, LOD; a later write of its image registers gives the map back to main memory's
 * address). With a number other than 0 the texture is kept by (number, version): the texels are read when that pair
 * is first drawn, so the host gives a new version whenever it writes them and keeps them unchanged and alive until the
 * frames that may draw them are drawn; a number keeps the sampling it was first bound with while its binding stands,
 * so the host gives a number to each sampling of the same texels. Number 0: read at every draw, and a copy made to that address (GX_AURORA_COPY_DEST_HOST) is drawn when
 * there is one.
 */
#define GX_AURORA_LOAD_TEXOBJ 0x0030

#define GX_AURORA_LOAD_TLUT 0x0031

#define GX_AURORA_DESTROY_COPY_TEX 0x0034

#define GX_AURORA_LOAD_COPY_SRC 0x0035

#define GX_AURORA_LOAD_COPY_DST 0x0036

#define GX_AURORA_LOAD_COPY_DEST 0x0037

/* (0x0032 / 0x0033 DESTROY_TEXOBJ / _TLUT, 0x0039 / 0x003A BEGIN / END_OFFSCREEN, 0x0040 DRAW_SIZED: no sender, their
 * readers deleted, render1-vk111) */

/**
 * Draw pre-merged triangles with a prebuilt index buffer, as written by the display
 * list optimizer (aurora::gx::dl::optimize). Must be followed by a u8 draw opcode
 * (vtxfmt | GX_TRIANGLES), a u16 vertex count, a u32 index count, that many u16
 * indices, then vertex count * vertex size bytes of packed vertex data. Index data
 * is always host-endian regardless of stream endianness.
 */
#define GX_AURORA_DRAW_INDEXED 0x0041

/** Sets whether subsequent draws wait for pipeline compilation. Followed by a u8 boolean. */
#define GX_AURORA_SET_DRAWS_BLOCKING 0x0042

/**
 * The game's draw marks (the host's, never the game's own bytes: the emulator's feed puts them into the stream it hands
 * Aurora, aurora_present.h): the object the following draws are, until the next mark. Followed by a u32 tag (bits 0-7:
 * 1 + the machine, 0 none; bits 8-15: the kind, aurora_present.h AURORA_TAG_*; bits 16-23: a burner's which). A display copy to the XFB clears it.
 */
#define GX_AURORA_SET_DRAW_TAG 0x0060

/**
 * The game's draw identities (the host's, as the marks: the native program's sim_rules_ident.c): what the following
 * draws are by the game's own records, until the next. Followed by a u32 material (aurora_present.h AURORA_IDENT_M_*:
 * the mesh record's layers, lighting, render flags and blend; 0 no mesh record) and a u32 object (AURORA_IDENT_O_*:
 * the course piece, the road strip, the machine part; 0 none). A display copy to the XFB clears them. Sent only to an
 * Aurora reporting AURORA_FEATURE_DRAW_IDENT; read by AURORA_GBUF's buffers and the ray tracer's capture, never by the
 * picture.
 */
#define GX_AURORA_SET_DRAW_IDENT 0x0061

/**
 * The host's full cover (AURORA_FEATURE_COVER, aurora_present.h): the picture so far is put aside by the copy with clear that
 * follows and is not shown again in this frame, nor read: whatever the frame drew before this command is seen by no one.
 * Followed by the u32 GX_AURORA_COVER_WORD. Aurora finds it in a frame's bytes before it decodes them and decodes what comes
 * before it with drawing off (state kept, no draw, no copy), then draws on from here; it checks every such frame by the
 * redraw cut's rule (gfx/recording.cpp) and stops leaving anything out for the run if one fails.
 */
#define GX_AURORA_COVER 0x0062

/**
 * The host's own drawing (AURORA_FEATURE_HOST_SCOPE, aurora_present.h): from a u32 1 to a u32 0 every draw is the host's,
 * whatever game code it runs and whatever mark it carries. In a picture between (AURORA_REDRAW) such a draw is as the true
 * picture has it, or moved by the host's correction its AURORA_TAG_VIEW mark's sub-kind names (aurora_present_redraw_host):
 * never the race's camera nor a race machine's. A draw in it with another mark is counted ("host draws not marked as the
 * host's", the redraw's log). A display copy to the XFB ends it.
 */
#define GX_AURORA_HOST_SCOPE 0x0063
#define GX_AURORA_COVER_WORD 0x434F5652u  // "COVR": with the command's bytes, a 7-byte pattern no frame has by chance
/**
 * (render1-a4o, render1-a4q) A PICTURE MADE ONCE FROM THE SCREEN AND KEPT (the Garage's stills, CHOOSE's cells at rest:
 * menu_gx_tile_keep / menu_gx_keep_rect; never a copy made every frame). Followed by a u32 word:
 * - GX_AURORA_KEEP_TILE ("TILE", menu_gx_tile_begin): a tile of the EFB begins (its own clear, its draws, its copy);
 * - GX_AURORA_KEEP_WORD ("KEEP", after the copy): this frame keeps the tile's picture;
 * - GX_AURORA_KEEP_TEND ("TEND", menu_gx_tile_end): the tile ends.
 * A true frame the present leaves out to catch up that holds a KEEP is decoded with drawing back on from each TILE to its
 * KEEP or TEND only (the kept tile's own drawing and its copy; aurora_present.cpp, stream.cpp): the picture kept is the one a
 * drawn frame keeps, and the frame stays left out. Any other word is read past.
 */
#define GX_AURORA_KEEP 0x0064
#define GX_AURORA_KEEP_WORD 0x4B454550u  // "KEEP"
#define GX_AURORA_KEEP_TILE 0x54494C45u  // "TILE"
#define GX_AURORA_KEEP_TEND 0x54454E44u  // "TEND"
/**
 * (render1-a4s) THE HOST IDS OF 0x60-0x67 THAT THE PRESENT READS (each has a taker): the exe sends these and drops the rest
 * of that range as dead (gfx_dev.c nogx_dead_host, through aurora_present.h's AURORA_HOST_TAKEN, checked equal to this set in
 * aurora_present.cpp). A new host id in 0x60-0x67 that the present reads JOINS THIS SET, or it never arrives (GX_AURORA_KEEP
 * did not, until render1-a4s).
 */
#define GX_AURORA_HOST_TAKEN(sub) ((sub) == GX_AURORA_COVER || (sub) == GX_AURORA_KEEP)

/**
 * The motion blur (AURORA_FEATURE_MBLUR, aurora_present.h; lib/gx/mblur.hpp): the world is drawn, the HUD and the host's 2D
 * come after. Here the EFB's picture so far is blurred along each pixel's own motion since the picture shown before (the
 * motion attachment, AURORA_MBLUR=1 at the start), for the true frame and every picture between drawn from it. Followed by a
 * u32 of flags (GX_AURORA_POST_CUT: the camera cut since the frame before, no motion this picture) and an f32 shutter time in
 * seconds (0: none drawn). At most once a frame; a frame without it is not blurred. Read only by an Aurora that reports the
 * feature; drawing off (before a GX_AURORA_COVER) it does nothing.
 */
#define GX_AURORA_POST 0x0068
#define GX_AURORA_POST_CUT 1u
/* Mirror mode (AURORA_FEATURE_MIRROR; lib/gx/mirror_vk.hpp): bits 8-9 of the flags, the columns of the display copy's rectangle
 * whose world is drawn left and right swapped (0 none, 1 the whole picture, 2 its halves apart: a split screen's views side by
 * side). After the motion blur, before the HUD. */
#define GX_AURORA_POST_MIRROR_SHIFT 8u
#define GX_AURORA_POST_MIRROR_MASK 0x300u
/**
 * The motion blur's held machine: the following draws marked as machine m's body or burner (GX_AURORA_SET_DRAW_TAG, bits 0-7
 * 1 + m) have no motion, until the next (the native menu's flights: the world smeared, the followed machine sharp). Followed by
 * a u32: 1 + the machine, 0 none. Kept across frames.
 */
#define GX_AURORA_MOTION_STILL 0x0069
/**
 * (render1-vk144) THE GAME's HUD's END: the game's HUD and the host's own parts of it (the course map) are drawn between
 * GX_AURORA_POST and this; the host's interface comes after it. A frame whose scene load holds the HUD (its share below 1:
 * lib/gx/sload.hpp) lays the picture kept at the post back here, by 1 - the share, so the hold covers the HUD alone. Followed
 * by a u32, the word "HUDE". At most once a frame, after the post.
 */
#define GX_AURORA_HUD_END 0x006A
#define GX_AURORA_HUD_END_WORD 0x48554445u  // "HUDE"

// The identity words (GX_AURORA_SET_DRAW_IDENT; the native program's port/native/sim/sim_rules_ident.c says where each
// comes from). The material, from the mesh record the model renderer sets up (fn_80075908 and its layer loop):
#define AURORA_IDENT_M_ON 0x80000000u      // a mesh record is drawing (0: no record: effects, the HUD, the menu)
#define AURORA_IDENT_M_LAYERS 0x3u         // its layer count (up to 3)
#define AURORA_IDENT_M_UNLIT (1u << 2)     // render flag 0x1: lighting off
#define AURORA_IDENT_M_REFLECT (1u << 3)   // a reflection layer (normal-made sphere map)
#define AURORA_IDENT_M_REFLECT_MUL (1u << 4)  // ... that multiplies (layer flag 0x400000) instead of adding
#define AURORA_IDENT_M_SPECULAR (1u << 5)  // a world-specular layer (0x8000)
#define AURORA_IDENT_M_MASK (1u << 6)      // an alpha-mask layer (0x2000)
#define AURORA_IDENT_M_BUMP (1u << 7)      // a bump layer (0x2)
#define AURORA_IDENT_M_ADD (1u << 8)       // a plain layer adding its texture (combine colour op 1: glow, light map, lane line)
#define AURORA_IDENT_M_VERTEX (1u << 9)    // vertex colours (0x100)
#define AURORA_IDENT_M_DISTORT (1u << 10)  // the indirect distortion pass (0x200)
#define AURORA_IDENT_M_MATCOLOUR (1u << 11)  // its own material and ambient colours (0x8)
#define AURORA_IDENT_M_SIMPLE (1u << 12)   // no texture stages (0x80)
#define AURORA_IDENT_M_NOFOG (1u << 13)    // no fog (0x4)
#define AURORA_IDENT_M_TWOSIDED (1u << 14) // two-sided (0x2)
#define AURORA_IDENT_M_TRANSLUCENT (1u << 15)  // in the model's translucent mesh list
#define AURORA_IDENT_M_SRC(m) (((m) >> 16) & 7u)  // the blend's source factor (GX codes: 1 ONE, 4 SRCALPHA, ...)
#define AURORA_IDENT_M_DST(m) (((m) >> 19) & 7u)  // its destination factor (1 ONE: additive; 5 INVSRCALPHA: the usual)
#define AURORA_IDENT_M_K(m) (((m) >> 22) & 0xFFu)  // the strongest reflection layer's strength (0x80 the game's default)
#define AURORA_IDENT_M_TEXALPHA (1u << 30) // a plain layer multiplying in its texture's alpha (cut-outs, grilles)
// The object:
#define AURORA_IDENT_O_KIND(o) ((o) & 0x1Fu)
#define AURORA_IDENT_ROAD 1u          // a track mesh on the road (within its checkpoints' half width)
#define AURORA_IDENT_SIDE 2u          // a track mesh beside it (rails, curbs)
#define AURORA_IDENT_TRACK_OTHER 3u   // the track's other parts (girders, supports further off)
#define AURORA_IDENT_GROUND 4u        // a course placement as big as a quarter of the course: the ground, the backdrop
#define AURORA_IDENT_BUILDING 5u      // any other course placement: buildings, props
#define AURORA_IDENT_SKY 6u           // the sky (placement flag 0x200000)
#define AURORA_IDENT_TRACK 7u         // a track placement not split by mesh (16-bit or skinned models)
#define AURORA_IDENT_BODY 17u         // a custom machine's parts (fn_1_151C3C): body, cockpit, booster
#define AURORA_IDENT_COCKPIT 18u
#define AURORA_IDENT_BOOSTER 19u
#define AURORA_IDENT_O_STRIP(o) (((o) >> 5) & 0x1Fu)  // a road strip: 1 + a static collision surface type, 16 + an AI area type
#define AURORA_IDENT_O_TRACKFLAG (1u << 10)  // placement flags 0x80010: the track, where the machines' drop shadows fall
#define AURORA_IDENT_O_SKYFLAG (1u << 11)    // placement flag 0x200000
#define AURORA_IDENT_O_NODEPTH (1u << 12)    // placement flag 0x800: drawn with no depth writes
#define AURORA_IDENT_O_ANIMATED (1u << 13)   // the placement has an animation or a skeleton
#define AURORA_IDENT_O_COLLIDER (1u << 14)   // its scene object has a collider
#define AURORA_IDENT_O_MINE (1u << 15)       // ... a mine's (collider flag 0x4000)
#define AURORA_IDENT_O_INDEX(o) ((o) >> 16)  // the placement's index in the course, or the part's id

/* (0x0050 / 0x0051, the readback captures: deleted at STEP F, nogx2) */

/* (0x0070 .. 0x0073, the display-list cache: deleted, render1-vk111; no list is drawn) */

/**
 * Main memory's writes, told by the host (aurora-present's raw stream, aurora_present_features
 * AURORA_FEATURE_TEX_WRITES). TEX_WRITES is followed by a u32 mode: 1, from here on every write to main memory a
 * texture can read is told by a MEM_WRITTEN before the first command that may read it, so a texture whose bytes were
 * hashed and not written since keeps its hash; 2, the same with a check (every texture hashed again, a reuse that would
 * have been wrong counted and said); 0, none told (every texture hashed at every use, the default). MEM_WRITTEN is
 * followed by a u32 physical address and a u32 byte count. Both are the host's own commands (never inside a list);
 * words big-endian, as the stream's.
 */
#define GX_AURORA_TEX_WRITES 0x0074
#define GX_AURORA_MEM_WRITTEN 0x0075
/**
 * (render1-vk96) A race's writes while it runs behind (a course switch's coming race, a view): followed by a u64, the host address
 * of that race's main memory (physical 0), a u32 physical address and a u32 byte count. Told by the host at the shown race's frame
 * front as MEM_WRITTEN is, for the textures bound in that race's own memory (the kits'); the hash memos stay the shown race's.
 * GX_AURORA_RAM_BASE implies every page of main memory written for the memos (the host tells no range at the cut).
 */
#define GX_AURORA_MEM_WRITTEN_IN 0x007D

/**
 * Main memory moves (aurora-present's raw stream, aurora_present_features AURORA_FEATURE_RAM_BASE): followed by a u64,
 * the host address of main memory (physical 0) from this command on, as aurora_present_start's `ram` was until it. The
 * host's own command (never inside a list), sent between two frames: the native program's cut from one race to the next
 * (the new race's arena). The host tells all of main memory written after it and drops its stored lists.
 */
#define GX_AURORA_RAM_BASE 0x0076

/**
 * A layer: another race drawn in the same frame (aurora-present's raw stream, aurora_present_features
 * AURORA_FEATURE_LAYER): followed by a u32 layer, a u32 flags, a u64, the host address of that race's main memory, and a
 * u32 cull word: the draw marks' kinds the layer never draws (bit k: kind k, a mark's bits 8-15; the host names them: the
 * native program's layers 1 and up show only their race's world, so it sends its HUD and 2D kinds; layer 0: 0).
 * Layer 0 is the shown race (the end of a layer: back to its state and its memory); 1 the outgoing race of a course
 * switch's fade, its picture copied by the host after it and laid over the shown one; 2 the coming race drawn once
 * before its fade to warm the pipelines and textures (never shown). Each layer keeps a GX state of its own across
 * frames (flags & GX_AURORA_LAYER_FORK: its state taken from the current one first); its main memory is switched for
 * it without moving the kept copies (a copy's key is its host address, so each race's copies stay apart), its textures
 * hashed afresh (the told writes are the shown race's), its draws given to neither the rays nor the motion. The
 * pictures between (AURORA_REDRAW): layer 1's perspective draws take the host's correction kind
 * (flags >> 8 & 0xFF) - 1 (the outgoing race's own camera), its followed machine's draws (flags >> 24, 0xFF none)
 * none; layer 2's none. Flags bits 16..19: the layer's render scale divisor (1 or 0 the picture's, 2 half). The
 * host's own command (never inside a list).
 * The layer's picture with a divisor over 1: the rectangle aurora_present.h AURORA_LAYER_SIDE names (render1-vk172).
 */
#define GX_AURORA_LAYER 0x0077
#define GX_AURORA_LAYER_FORK 1u
/* flags & GX_AURORA_LAYER_DROP: no switch; the kept copies whose keys lie in the main memory at the command's address
 * are dropped (a race freed). A live cut (GX_AURORA_RAM_BASE after a GX_AURORA_LAYER_FORK of layer 1) keeps the
 * outgoing race's copies at its own keys as well as moving them to the new memory, so its layer still finds its own
 * (each machine's drop-shadow picture, drawn once): they go with this. */
#define GX_AURORA_LAYER_DROP 2u
/* flags & GX_AURORA_LAYER_NO_COPY_WAIT: no switch; the drop shadows' pictures drawn up to the second display copy from here
 * are not waited for (RenderPass::copyWaits): a live cut's first drawing of them asks for their pipelines without holding
 * a picture, and the host draws them again once those are made (the native program: at the fade's end) */
#define GX_AURORA_LAYER_NO_COPY_WAIT 4u
/* Layers 3 .. GX_AURORA_LAYERS - 1: views (the native program's picture in picture: another instance's race drawn into the
 * shown frame each frame, its picture copied by the host and laid where it wants; AURORA_FEATURE_VIEW_LAYERS). Each keeps a GX
 * state of its own as layers 1 and 2 do; its perspective draws take no correction in pictures between (as drawn).
 * flags & GX_AURORA_LAYER_STILL (any layer but 0): its draws are drawn in true frames only. The passes at a held frame's
 * start that hold only still layers' draws (their copies made there stand) are left out of its pictures between, as the
 * offscreen skip leaves out its passes (the first of them must begin with the EFB cleared whole). */
#define GX_AURORA_LAYERS 11u
#define GX_AURORA_LAYER_STILL (1u << 20)

/**
 * A texture made ahead (aurora-present's raw stream, aurora_present_features AURORA_FEATURE_PREPARE_TEXTURE): followed
 * by the u32s of its texture registers as the stream would load them, mode0, mode1, image0 (its size and format) and
 * image3 (its address; only the mips' rule reads the registers beyond the size), then a u32 byte count and its texels
 * (as main memory holds them; the count is GXGetTexBufferSize's for those registers). Hashed, decoded and uploaded into
 * the content cache now, so a later draw of the same bytes finds it there; nothing of the GX state changes. The host's
 * own command (never inside a list): the native program's next race, whose textures its cut would otherwise make all at
 * once at their first draws. Palette formats are left out (their TLUTs are not given).
 */
#define GX_AURORA_PREPARE_TEXTURE 0x0090

/**
 * EFB copies named by a host key (aurora-present's raw stream, aurora_present_features AURORA_FEATURE_HOST_COPIES):
 * followed by a u32 physical address (BP 0x4B's, as a copy trigger reads it: the register's 21 bits times 32) and a
 * u64 host address, the key. From here on a copy to a texture (BP 0x52 without the display bit) whose BP 0x4B address
 * is that physical address is named by the key, in place of the address's place in main memory (its size and format
 * are the trigger's, as for any copy), until the next such command (key 0: none). The host keeps that address for
 * these copies alone (no texture of main memory is read there) and sends the command before each copy whose key
 * changes. The copy is drawn by a texture whose host address is the key (GX_AURORA_LOAD_TEXOBJ, number 0); drawn
 * before any copy was made there, the key's own bytes are read as texels, so the host gives it memory of the copy's
 * size. GX_AURORA_DESTROY_COPY_TEX (a u64) lets the copy go before the host's memory is used again. The host's own
 * command (never inside a list).
 */
#define GX_AURORA_COPY_DEST_HOST 0x0078
/*
 * fzr's scene packets (lib/fzr/fzr.hpp; aurora_present_features AURORA_FEATURE_FZR): a u8 part (fzr::Part), a u8 op, a u32 size
 * and that many bytes, the part's own. Read at their place in the stream, in the layer they are in; a part that is off
 * (AURORA_FZR) reads past them. The host's own command, never inside a display list.
 */
#define GX_AURORA_FZR 0x0079
/*
 * The scene load (lib/gx/sload.hpp; aurora_present_features AURORA_FEATURE_SCENE_LOAD): a u32 size and that many bytes, the
 * host's numbers in its own byte order (the anchor machine and its frame in this frame's view, the clock, the front, the steps).
 * Sent where the world is drawn, right before GX_AURORA_POST, at most once a frame; it holds for that frame alone. The picture
 * so far becomes the void, a violet glow, a see-through blue and the real picture by each pixel's own clock; the anchor's body
 * stays as drawn. The host's own command, never inside a display list.
 */
#define GX_AURORA_SCENE_LOAD 0x007A
// (render1 step 2) a packet (lib/fzr/packet.hpp): a u32 size (big-endian), then the packet. The host puts it in the stream at its
// mark (0x007B, the host's own: never passed on), as a typed list entry of its own kind (tlist kPacket) or, in a layer, as bytes
#define GX_AURORA_PACKET 0x007C

#define GX2_SET_POLYGON_OFFSET 0x1000

/*
 * Debug marker stuff
 */

/**
 * Pushes a debug group to the backend graphics API. These may show in debugging tools such as RenderDoc.
 * It is considered an error to have unpopped debug groups at the end of the frame. They will be automatically cleared.
 */
void GXPushDebugGroup(const char* label);

/**
 * Pop a debug group previously pushed via GXPushDebugGroup().
 */
void GXPopDebugGroup();

/**
 * Sends a debug marker to the backend graphics API. These may show in debugging tools such as RenderDoc.
 */
void GXInsertDebugMarker(const char* label);

typedef enum _AuroraViewportPolicy {
  AURORA_VIEWPORT_FIT = 0,     // Preserve logical aspect in the content framebuffer
  AURORA_VIEWPORT_STRETCH = 1, // Match content framebuffer aspect to the native surface
  AURORA_VIEWPORT_NATIVE = 2,  // Use active framebuffer pixels directly
} AuroraViewportPolicy;

/**
 * Configures content framebuffer sizing and how GXSetViewport/GXSetScissor parameters are applied to rendering.
 * When AURORA_VIEWPORT_NATIVE is used, GXSetTexCopySrc/GXSetTexCopyDst will use native framebuffer resolution.
 */
void AuroraSetViewportPolicy(AuroraViewportPolicy policy);

/**
 * Retrieves the current content framebuffer size.
 */
void AuroraGetRenderSize(u32* width, u32* height);

/**
 * Flush pending GX state and wait for FIFO processing without signaling a draw-done callback.
 */
void AuroraGXSync(void);

/**
 * When true, GX draws block and wait for their pipeline compilation to complete, if not already done.
 * When false, GX draws are skipped if their pipeline is not yet compiled.
 * Defaults to false ("async pipelines"). Applies to all future draws.
 */
void AuroraSetDrawsBlocking(bool blocking);

/**
 * Sets the actual render viewport in native framebuffer coordinates.
 * Overrides the automatically scaled values set by the logical GXSetViewport.
 */
void GXSetViewportRender(f32 left, f32 top, f32 wd, f32 ht, f32 nearz, f32 farz);

/**
 * Sets the actual render scissor in native framebuffer coordinates.
 * Overrides the automatically scaled values set by the logical GXSetScissor.
 */
void GXSetScissorRender(u32 left, u32 top, u32 wd, u32 ht);

void GX2SetPolygonOffset(f32 mFrontOffset, f32 mFrontScale, f32 mBackOffset, f32 mBackScale, f32 mClamp);

/**
 * Load an arbitrary 4x4 projection matrix, avoiding the 6-parameter hardware encoding.
 */
void GXSetProjectionFull(const void* mtx);

/**
 * Create an offscreen framebuffer and switch rendering to it.
 * All subsequent GX rendering will target this framebuffer until GXRestoreFrameBuffer() is called.
 * Use GXCopyTex to resolve the offscreen content into a texture.
 */
void GXCreateFrameBuffer(u32 width, u32 height);

/**
 * Restore rendering to the main EFB framebuffer.
 * Must be called after GXCreateFrameBuffer() to resume normal rendering.
 */
void GXRestoreFrameBuffer(void);

/* (The asynchronous readback APIs, AuroraReadback*: the captures and the Get deleted at STEP F, nogx2, the streams and
 * lib/gfx/readback with them by render1-vk6: nothing made a readback job; kept in git history.) */

#if __cplusplus
}
#endif

#endif
