#include "mcp/McpCatalog.h"
#include "mcp/McpJson.h"

namespace prism::mcp {
namespace {

const QStringList kSourceKinds = {
    QStringLiteral("video"),     QStringLiteral("image"),  QStringLiteral("audio"),
    QStringLiteral("slideshow"), QStringLiteral("camera"), QStringLiteral("canvas"),
    QStringLiteral("shader"),    QStringLiteral("text"),   QStringLiteral("shape"),
    QStringLiteral("svg_template"), QStringLiteral("ndi"),
    QStringLiteral("scene"), QStringLiteral("scene_input")};

const QStringList kPanicModes = {QStringLiteral("none"), QStringLiteral("blackout"),
                                 QStringLiteral("freeze"), QStringLiteral("stay_tuned")};

const QStringList kDecks = {QStringLiteral("live"), QStringLiteral("staging")};

QJsonObject clipRefProps()
{
    return {{QStringLiteral("clip"),
             stringProp(QStringLiteral(
                 "Clip id from inspect({clips:true}) — the node id as a string or number. "
                 "Required; ops never fall back to the current deck assignment."))}};
}

QJsonObject sceneRefProps()
{
    return {{QStringLiteral("scene"),
             stringProp(QStringLiteral("Scene id from list_scenes, or its 1-based position in the list."))}};
}

QJsonObject mergeProps(QJsonObject a, const QJsonObject &b)
{
    for (auto it = b.begin(); it != b.end(); ++it)
        a.insert(it.key(), it.value());
    return a;
}

struct Op {
    const char *name;
    const char *toolbox;
    const char *when;
    const char *description;
    QJsonObject schema;
    bool readOnly = false;
    bool destructive = false;
    bool idempotent = false;
};

const QList<Op> &ops()
{
    static const QList<Op> k = {
        {"list_clips", "sources", "See what is on the graph",
         "List input clips. Returns {clips:[{id, name, kind, path, onLive, onStaging}]}. "
         "inspect({clips:true}) is richer.",
         objectSchema({}), true, false, true},
        {"list_source_kinds", "sources", "See which source types add_source accepts",
         "List kinds that add_source / add_clip understand, with a short hint for each.",
         objectSchema({}), true, false, true},
        {"list_cameras", "sources", "Pick a camera for add_source",
         "Enumerate attached cameras. Returns {cameras:[{index, id, label, default}]}. "
         "Pass id (preferred) or index to add_source({kind:\"camera\"}).",
         objectSchema({}), true, false, true},
        {"list_ndi_sources", "sources", "Pick an NDI sender for add_source",
         "Discover NDI senders on the LAN (blocks up to ~2s). Returns {sources:[name,…]} "
         "or not_found when NDI is not built in.",
         objectSchema({}), true, false, true},
        {"add_clip", "sources", "Bring a media file onto the graph",
         "Add a local video, image, or audio file as an input clip. Auto-detects kind from "
         "the path. Returns {id, name, kind}. Added to the edited scene; put the scene on a "
         "deck with stage_scene.",
         objectSchema({{QStringLiteral("path"),
                        stringProp(QStringLiteral("Absolute file path"))},
                       {QStringLiteral("name"),
                        stringProp(QStringLiteral("Display name (default: file stem)"))}},
                      {QStringLiteral("path")})},
        {"add_source", "sources", "Create a live or generated source",
         "Add a non-file source. kind is required. Extra fields depend on kind: "
         "text needs text; svg_template needs template (built-in id or .svg path) and optional params; shader needs code (a default gradient is used if "
         "omitted); camera uses camera/index; slideshow needs path (folder); canvas uses "
         "w/h/fill/color; ndi needs ndi (sender name from list_ndi_sources); scene needs scene (id or 1-based "
         "position) and fails if that scene would contain itself. Returns {id, name, kind}.",
         objectSchema({{QStringLiteral("kind"),
                        enumProp(QStringLiteral("Source kind"), kSourceKinds)},
                       {QStringLiteral("name"), stringProp(QStringLiteral("Display name"))},
                       {QStringLiteral("path"),
                        stringProp(QStringLiteral("File or folder path (video/image/audio/slideshow)"))},
                       {QStringLiteral("text"), stringProp(QStringLiteral("text kind: overlay string"))},
                       {QStringLiteral("template"),
                        stringProp(QStringLiteral("svg_template kind: built-in id (clock, countdown_timer, "
                                                  "cricket_score_bar, cricket_score_table, lower_third, "
                                                  "news_ticker, live_bug) or path of an .svg file"))},
                       {QStringLiteral("params"),
                        objectProp(QStringLiteral("svg_template kind: {token: value} overrides"))},
                       {QStringLiteral("code"), stringProp(QStringLiteral("shader kind: GLSL fragment"))},
                       {QStringLiteral("camera"),
                        stringProp(QStringLiteral("camera kind: device id from list_cameras"))},
                       {QStringLiteral("index"),
                        integerProp(QStringLiteral("camera kind: 0-based index if camera id omitted"))},
                       {QStringLiteral("ndi"),
                        stringProp(QStringLiteral("ndi kind: sender name from list_ndi_sources"))},
                       {QStringLiteral("scene"),
                        stringProp(QStringLiteral("scene kind: scene id from list_scenes, or its 1-based position"))},
                       {QStringLiteral("w"), integerProp(QStringLiteral("canvas kind: width px (default 1280)"))},
                       {QStringLiteral("h"), integerProp(QStringLiteral("canvas kind: height px (default 720)"))},
                       {QStringLiteral("fill"),
                        enumProp(QStringLiteral("canvas kind: fill"),
                                 {QStringLiteral("checkered"), QStringLiteral("transparent"),
                                  QStringLiteral("color")})},
                       {QStringLiteral("color"),
                        stringProp(QStringLiteral("canvas/text: #RRGGBB or #AARRGGBB"))}},
                      {QStringLiteral("kind")})},
        {"remove_clip", "sources", "Delete an input clip",
         "Remove a clip from the graph. If it is on a deck, that deck is cleared.",
         objectSchema(clipRefProps(), {QStringLiteral("clip")}), false, true},
        {"rename_clip", "sources", "Change a clip's display name",
         "Rename a clip. Does not rename the file on disk.",
         objectSchema(mergeProps(clipRefProps(),
                                 {{QStringLiteral("name"),
                                   stringProp(QStringLiteral("New display name"))}}),
                      {QStringLiteral("clip"), QStringLiteral("name")})},
        {"set_text", "sources", "Update a text overlay",
         "Replace the string (and optional colour) on a text clip. Fails type_mismatch if the "
         "clip is not kind text. Decks showing it reload.",
         objectSchema(mergeProps(clipRefProps(),
                                 {{QStringLiteral("text"), stringProp(QStringLiteral("New overlay text"))},
                                  {QStringLiteral("color"),
                                   stringProp(QStringLiteral("Fill colour #RRGGBB or #AARRGGBB"))}}),
                      {QStringLiteral("clip"), QStringLiteral("text")})},
        {"set_svg_params", "sources", "Update an SVG template's parameters",
         "Merge {token: value} overrides into an svg_template clip's parameters. Fails "
         "type_mismatch otherwise. Decks showing it reload.",
         objectSchema(mergeProps(clipRefProps(),
                                 {{QStringLiteral("params"),
                                   objectProp(QStringLiteral("{token: value} overrides"))}}),
                      {QStringLiteral("clip"), QStringLiteral("params")})},
        {"set_shader", "sources", "Update a GLSL source",
         "Replace shaderCode on a shader clip. Fails type_mismatch otherwise.",
         objectSchema(mergeProps(clipRefProps(),
                                 {{QStringLiteral("code"),
                                   stringProp(QStringLiteral("GLSL fragment shader"))}}),
                      {QStringLiteral("clip"), QStringLiteral("code")})},

        {"set_scene_source", "sources", "Point a scene source at another scene",
         "Retarget a scene-kind clip to another scene (the scene is rendered inside the edited scene). "
         "Fails type_mismatch if the clip is not kind scene, and bad_args if the target would create "
         "a cycle (a scene containing itself, directly or through other scenes).",
         objectSchema(mergeProps(clipRefProps(), sceneRefProps()),
                      {QStringLiteral("clip"), QStringLiteral("scene")})},

        {"list_scenes", "decks", "See the scene list",
         "List the show's scenes. Returns {scenes:[{id, index, name, live, staging, edited, endAction, "
         "transition:{mode,durationMs}|null, autoAdvanceMs, advanceOnMediaEnd, keepResident, excludeFromPost, "
         "post, hotkey, warning}], postSceneId: id|null}. post marks the post-processing scene.",
         objectSchema({}), true, false, true},
        {"stage_scene", "decks", "Put a scene on Staging (next up)",
         "Load a scene onto the Staging deck (the next-up deck, shown on the left). It does not go on "
         "air until take or cut. scene is a scene id or its 1-based position in list_scenes.",
         objectSchema(sceneRefProps(), {QStringLiteral("scene")})},
        {"add_scene", "decks", "Add a scene",
         "Add a scene with Output and Audio Output nodes after the edited scene. Optional name. "
         "Returns the new scene.",
         objectSchema({{QStringLiteral("name"), stringProp(QStringLiteral("Scene name"))}})},
        {"enter_scene", "decks", "Edit a scene's graph",
         "Make a scene the one the graph and source tools (list_nodes, add_*_node, connect, add_source, …) "
         "operate on.",
         objectSchema(sceneRefProps(), {QStringLiteral("scene")})},
        {"take_scene", "decks", "Stage a scene and take it",
         "Stage the scene and start the take in one step, using the scene's own transition or the show "
         "default. Fails with conflict if the scene is already Live or a take is running.",
         objectSchema(sceneRefProps(), {QStringLiteral("scene")})},
        {"remove_scene", "decks", "Delete a scene",
         "Remove a scene from the show. Fails with conflict for the Live scene, the last scene, or during a take.",
         objectSchema(sceneRefProps(), {QStringLiteral("scene")}), false, true},
        {"reorder_scene", "decks", "Move a scene in the list",
         "Move a scene to a 1-based position in list_scenes.",
         objectSchema(mergeProps(sceneRefProps(),
                                 {{QStringLiteral("to"),
                                   integerProp(QStringLiteral("New 1-based position"))}}),
                      {QStringLiteral("scene"), QStringLiteral("to")})},
        {"duplicate_scene", "decks", "Copy a scene",
         "Duplicate a scene with its graph. Returns the new scene.",
         objectSchema(sceneRefProps(), {QStringLiteral("scene")})},
        {"exit_scene", "decks", "Stop editing a scene",
         "Leave the edited scene so no scene is the target of graph and source tools.", objectSchema({})},
        {"set_scene_props", "decks", "Edit scene settings",
         "Set any of a scene's properties. transition overrides the show default for the take into this "
         "scene ({mode: name or index from list_transitions, durationMs}); null clears the override. "
         "endAction is hold, loop, autoAdvance or black. hotkey is a portable key chord, \"\" clears it.",
         objectSchema(mergeProps(sceneRefProps(),
                                 {{QStringLiteral("name"), stringProp(QStringLiteral("Scene name"))},
                                  {QStringLiteral("color"), stringProp(QStringLiteral("Scene color, e.g. #ff0000"))},
                                  {QStringLiteral("notes"), stringProp(QStringLiteral("Operator notes"))},
                                  {QStringLiteral("endAction"),
                                   enumProp(QStringLiteral("What happens when the scene's media ends"),
                                            {QStringLiteral("hold"), QStringLiteral("loop"),
                                             QStringLiteral("autoAdvance"), QStringLiteral("black")})},
                                  {QStringLiteral("autoAdvanceMs"),
                                   integerProp(QStringLiteral("Auto-advance delay in ms, 0 = off"))},
                                  {QStringLiteral("advanceOnMediaEnd"),
                                   boolProp(QStringLiteral("Advance when the media ends"))},
                                  {QStringLiteral("keepResident"),
                                   boolProp(QStringLiteral("Keep the scene loaded so switching to it is instant (uses more memory)"))},
                                  {QStringLiteral("excludeFromPost"),
                                   boolProp(QStringLiteral("Do not apply the post-processing scene to this scene"))},
                                  {QStringLiteral("transition"),
                                   objectProp(QStringLiteral("{mode, durationMs} or null to clear"))},
                                  {QStringLiteral("hotkey"), stringProp(QStringLiteral("Key chord"))}}),
                      {QStringLiteral("scene")})},
        {"set_post_scene", "decks", "Set the post-processing scene",
         "Make a scene the show's post-processing scene: every other scene's picture is run through its "
         "graph, with the scene_input source node standing for the scene being processed. Omit scene or "
         "pass null to clear it. The post scene itself is never post-processed; set_scene_props "
         "excludeFromPost opts a scene out. Returns {postSceneId: id|null}.",
         objectSchema(sceneRefProps())},
        {"set_default_transition", "decks", "Show-wide default transition",
         "Set the transition used for scenes without their own override.",
         objectSchema({{QStringLiteral("mode"),
                        stringProp(QStringLiteral("Transition name from list_transitions, or 0-based index"))},
                       {QStringLiteral("durationMs"), integerProp(QStringLiteral("Duration in milliseconds"))}},
                      {QStringLiteral("mode"), QStringLiteral("durationMs")})},
        {"preflight", "decks", "Check the show for missing media",
         "Scan every scene for missing files, devices and scene references. Returns {issues:[{kind: missing_file|missing_device|missing_scene|scene_cycle|history_memory|resident_memory|missing_post_scene|post_without_input, "
         "sceneId, scene, source, detail}]}.",
         objectSchema({}), true, false, true},
        {"play", "decks", "Play a deck", "Start playback on the Live or Staging deck.",
         objectSchema({{QStringLiteral("deck"), enumProp(QStringLiteral("Which deck"), kDecks)}},
                      {QStringLiteral("deck")})},
        {"pause", "decks", "Pause a deck", "Pause playback on the Live or Staging deck.",
         objectSchema({{QStringLiteral("deck"), enumProp(QStringLiteral("Which deck"), kDecks)}},
                      {QStringLiteral("deck")})},
        {"seek", "decks", "Scrub a deck",
         "Seek the Live or Staging deck to `at` seconds. No-op for live sources.",
         objectSchema({{QStringLiteral("deck"), enumProp(QStringLiteral("Which deck"), kDecks)},
                       {QStringLiteral("at"), numberProp(QStringLiteral("Seconds from start"))}},
                      {QStringLiteral("deck"), QStringLiteral("at")})},
        {"set_speed", "sources", "Change a clip's playback rate",
         "Set the clip's speed setting. Clamped to 0.25–4.0. Fails type_mismatch unless the clip is a "
         "video or audio file. Applied live if the clip is on a deck.",
         objectSchema(mergeProps(clipRefProps(),
                                 {{QStringLiteral("speed"),
                                   numberProp(QStringLiteral("Playback rate (1 = normal)"))}}),
                      {QStringLiteral("clip"), QStringLiteral("speed")})},

        {"set_transition_progress", "transition", "Move the T-bar",
         "Set transition progress from Live toward Staging: 0 = Live fully on air, 100 = Staging fully on "
         "air. Stops a running take. Reading back after a completed take gives 0 because the Staging "
         "content has become Live.",
         objectSchema({{QStringLiteral("value"),
                        integerProp(QStringLiteral("0..100"))}},
                      {QStringLiteral("value")})},
        {"cut", "transition", "Hard-cut Staging to Live",
         "Instant cut: Staging content goes on air immediately, the former Live content moves to Staging, "
         "and progress resets to 0.", objectSchema({})},
        {"take", "transition", "Animate Staging onto Live",
         "Animate progress from Live to Staging over the current transition duration using the selected "
         "transition mode. When it finishes the Staging content becomes Live, the former Live content "
         "moves to Staging, and progress resets to 0.",
         objectSchema({})},
        {"list_transitions", "transition", "See available transition modes",
         "Returns {modes:[name,…], current, index, duration}.", objectSchema({}), true, false, true},
        {"set_transition", "transition", "Pick the transition look",
         "Set the transition by name (from list_transitions) or 0-based index.",
         objectSchema({{QStringLiteral("mode"),
                        stringProp(QStringLiteral("Transition name from list_transitions"))},
                       {QStringLiteral("index"),
                        integerProp(QStringLiteral("0-based index if mode is omitted"))}})},
        {"set_duration", "transition", "How long a take lasts",
         "Set take duration in seconds.",
         objectSchema({{QStringLiteral("seconds"),
                        numberProp(QStringLiteral("Duration in seconds"))}},
                      {QStringLiteral("seconds")})},

        {"set_panic", "panic", "Emergency program output",
         "none = clear; blackout = black frame; freeze = hold the current frame; "
         "stay_tuned = branded slate. Audio is muted for every mode except none.",
         objectSchema({{QStringLiteral("mode"), enumProp(QStringLiteral("Panic mode"), kPanicModes)}},
                      {QStringLiteral("mode")})},

        {"start_recording", "output", "Record program",
         "Start program recording. Pass dir if no save location is set yet. Returns {dir}.",
         objectSchema({{QStringLiteral("dir"),
                        stringProp(QStringLiteral("Output folder (optional if already set in the UI)"))}})},
        {"stop_recording", "output", "Stop every recorder",
         "Stop program and per-track recordings.", objectSchema({})},
        {"recording_status", "output", "See if we are recording",
         "Returns {active, elapsed, tracks, dir}.", objectSchema({}), true, false, true},
        {"set_ndi", "output", "Send program over NDI",
         "Enable or disable NDI program output. Optional name is the NDI stream name.",
         objectSchema({{QStringLiteral("enabled"), boolProp(QStringLiteral("On/off"))},
                       {QStringLiteral("name"), stringProp(QStringLiteral("NDI stream name"))}},
                      {QStringLiteral("enabled")})},
        {"set_virtual_camera", "output", "Send program to a virtual camera",
         "Enable or disable the virtual camera sink (v4l2loopback / DirectShow).",
         objectSchema({{QStringLiteral("enabled"), boolProp(QStringLiteral("On/off"))}},
                      {QStringLiteral("enabled")})},

        {"save_session", "session", "Write the open session to disk",
         "Save the current graph, decks, and mixer state to a .psm file. Path is required.",
         objectSchema({{QStringLiteral("path"),
                        stringProp(QStringLiteral("Absolute .psm path"))}},
                      {QStringLiteral("path")})},
        {"load_session", "session", "Open a saved session",
         "Load a .psm session, replacing the current graph. Path is required.",
         objectSchema({{QStringLiteral("path"),
                        stringProp(QStringLiteral("Absolute .psm path"))}},
                      {QStringLiteral("path")}),
         false, true},

        {"list_process_effects", "graph", "See which process nodes can be added",
         "List video process effects. Returns {effects:[{id, name, slug, params}]} with default "
         "params. Pass name, slug, or id to add_process_node.",
         objectSchema({}), true, false, true},
        {"list_nodes", "graph", "See the whole node graph",
         "List every node of the edited scene (input, process, layer, output, …) and connections. "
         "Same payload as inspect({graph:true}).graph. Returns {output, nodes, connections}.",
         objectSchema({}), true, false, true},
        {"list_osc_controls", "graph", "See received OSC control addresses",
         "List the OSC control addresses (anything not under /prism/) the OSC server has received, "
         "newest first, with their latest value. Use an address as a modulator input \"osc:<address>\". "
         "Requires OSC enabled in the service settings. Returns {controls:[{address, value}]}.",
         objectSchema({}), true, false, true},
        {"add_process_node", "graph", "Add a video effect on the blue chain",
         "Place a process node (Crop, Flip, Blur, …). effect is required (name, slug, or id from "
         "list_process_effects). Optional params merge over defaults. Optional x/y are scene "
         "coordinates. Does not wire it — call connect. The Shader effect takes its full GLSL in "
         "params.code (see docs/shader-data-interface.md). Returns {id, effect, name, params}.",
         objectSchema({{QStringLiteral("effect"),
                        stringProp(QStringLiteral("Effect name, slug (crop, chroma_key), or numeric id"))},
                       {QStringLiteral("params"),
                        objectProp(QStringLiteral("Parameter overlay; merged onto the effect defaults"))},
                       {QStringLiteral("x"), numberProp(QStringLiteral("Scene X (auto if omitted)"))},
                       {QStringLiteral("y"), numberProp(QStringLiteral("Scene Y (auto if omitted)"))}},
                      {QStringLiteral("effect")})},
        {"add_layer_node", "graph", "Add a Layer compositor",
         "Place a Layer switching node (multi-input composite). Wire inputs with connect "
         "(to_port is the layer slot). Returns {id, type:\"layer\"}.",
         objectSchema({{QStringLiteral("x"), numberProp(QStringLiteral("Scene X"))},
                       {QStringLiteral("y"), numberProp(QStringLiteral("Scene Y"))}})},
        {"connect", "graph", "Wire two nodes",
         "Connect from → to. kind defaults to auto (tries video chain first). to_port is the "
         "destination slot for Layer / mixer (0-based), or the name of an extra input port on a "
         "multi-input effect (blend: \"b\", mask: \"mask\", switch: \"in1\"..). Returns "
         "{from, to, kind, kindName}.",
         objectSchema({{QStringLiteral("from"),
                        stringProp(QStringLiteral("Source node id"))},
                       {QStringLiteral("to"),
                        stringProp(QStringLiteral("Destination node id"))},
                       {QStringLiteral("kind"),
                        stringProp(QStringLiteral(
                            "chain (default), script_to_data, clip_to_shader_audio, "
                            "or omit for auto"))},
                       {QStringLiteral("to_port"),
                        QJsonObject{{QStringLiteral("type"),
                                     QJsonArray{QStringLiteral("integer"), QStringLiteral("string")}},
                                    {QStringLiteral("description"),
                                     QStringLiteral("Destination input slot (Layer / mixer) or "
                                                    "input port name (e.g. \"b\")")}}}},
                      {QStringLiteral("from"), QStringLiteral("to")})},
        {"disconnect", "graph", "Cut a wire",
         "Remove the connection from → to. Optional to_port to target one slot.",
         objectSchema({{QStringLiteral("from"), stringProp(QStringLiteral("Source node id"))},
                       {QStringLiteral("to"), stringProp(QStringLiteral("Destination node id"))},
                       {QStringLiteral("to_port"),
                        integerProp(QStringLiteral("Destination slot if the dest has several"))}},
                      {QStringLiteral("from"), QStringLiteral("to")})},
        {"set_process_params", "graph", "Change a process node's parameters",
         "Merge params onto a process node (e.g. Crop x/y/w/h). Decks rebuild. Fails type_mismatch "
         "if node is not a process node. Optional bypass:true/false skips the effect "
         "(passes the main input through).",
         objectSchema({{QStringLiteral("node"), stringProp(QStringLiteral("Process node id"))},
                       {QStringLiteral("params"),
                        objectProp(QStringLiteral("Keys to merge, e.g. {\"x\":0.1,\"w\":0.8}"))},
                       {QStringLiteral("bypass"), boolProp(QStringLiteral("Skip this effect"))}},
                      {QStringLiteral("node")})},
        {"add_modulator_node", "graph", "Add an LFO, envelope, random or other modulator",
         "Place a Modulator node whose float output can drive any numeric parameter (see bind_param). "
         "kind is lfo (default), envelope, map_range, smooth, random, trigger, counter, toggle, "
         "math or control_in (in scaled to min..max). params merge over the defaults: shape (0 sine, 1 triangle, 2 saw, 3 square, 4 pulse, "
         "5 random), sync, rateHz, rateBeats, phase, width, seed, min, max; in / b (fallback when the \"in\" / \"b\" "
         "socket is not wired: a number or \"osc:<address>\"; wire a modulator, audio analyzer or script into the socket with "
         "connect instead, and pick the analyzer band or script field with inField / bField, default \"level\"), attackMs, releaseMs, "
         "inMin, inMax, outMin, outMax, clamp, curve, timeMs, smooth, threshold, durationMs, steps, op. "
         "Returns {id, type, kind}; list_nodes shows each modulator's live value.",
         objectSchema({{QStringLiteral("kind"),
                        stringProp(QStringLiteral("lfo, envelope, map_range, smooth, random, trigger, "
                                                  "counter, toggle, math or control_in"))},
                       {QStringLiteral("params"),
                        objectProp(QStringLiteral("Parameter overlay, e.g. {\"rateHz\":0.5,\"max\":100}"))},
                       {QStringLiteral("x"), numberProp(QStringLiteral("Scene X (auto if omitted)"))},
                       {QStringLiteral("y"), numberProp(QStringLiteral("Scene Y (auto if omitted)"))}})},
        {"set_modulator_params", "graph", "Change a modulator's kind or parameters",
         "Merge params (and optionally kind) onto a Modulator node. Fails type_mismatch for other nodes.",
         objectSchema({{QStringLiteral("node"), stringProp(QStringLiteral("Modulator node id"))},
                       {QStringLiteral("kind"), stringProp(QStringLiteral("Optional new kind name"))},
                       {QStringLiteral("params"),
                        objectProp(QStringLiteral("Keys to merge, e.g. {\"sync\":true,\"rateBeats\":0.5}"))}},
                      {QStringLiteral("node")})},
        {"bind_param", "graph", "Drive a parameter with a modulator",
         "Drive a numeric parameter of node from a Modulator: the parameter gets its own input socket, "
         "the modulator is wired into it, and the expression (default \"input\") is evaluated about 30 "
         "times a second. Expressions can use input (the value wired into the socket), t, bpm, beat and "
         "globals.<name>. param is the expression key: for a process node the effect parameter name "
         "(\"opacity\" or \"params.opacity\"), otherwise the node parameter (e.g. \"volume\"). Omit "
         "modulator to remove the binding. Not undoable.",
         objectSchema({{QStringLiteral("node"), stringProp(QStringLiteral("Node whose parameter is driven"))},
                       {QStringLiteral("param"), stringProp(QStringLiteral("Parameter name"))},
                       {QStringLiteral("modulator"),
                        stringProp(QStringLiteral("Modulator node id; omit to unbind"))}},
                      {QStringLiteral("node"), QStringLiteral("param")})},
        {"remove_node", "graph", "Delete any graph node",
         "Remove an input, process, layer, or mixer node. The Output node cannot be deleted while "
         "other nodes exist.",
         objectSchema({{QStringLiteral("node"), stringProp(QStringLiteral("Node id"))}},
                      {QStringLiteral("node")}),
         false, true},
    };
    return k;
}

QJsonObject opTool(const Op &op)
{
    return toolDef(QString::fromUtf8(op.name),
                   QStringLiteral("When: %1. %2")
                       .arg(QString::fromUtf8(op.when), QString::fromUtf8(op.description)),
                   op.schema, toolAnnotations(op.readOnly, op.destructive, op.idempotent));
}

QJsonArray endpointList()
{
    QJsonArray endpoints;
    endpoints.append(QStringLiteral("/mcp"));
    for (const QString &name : toolboxNames())
        endpoints.append(QStringLiteral("/mcp/") + name);
    return endpoints;
}

} // namespace

QStringList toolboxNames()
{
    return {QStringLiteral("sources"), QStringLiteral("decks"), QStringLiteral("transition"),
            QStringLiteral("panic"),   QStringLiteral("output"), QStringLiteral("session"),
            QStringLiteral("graph")};
}

QString agentGuideText()
{
    return QStringLiteral(
        "Prism MCP agent guide\n"
        "\n"
        "Workflow:\n"
        "1. Call catalog on POST /mcp (homepage).\n"
        "2. Call toolbox({name}) for JSON schemas of ops in that toolbox.\n"
        "3. Call apply({ops:[{tool, args}, …]}) to run one or many mutations in order.\n"
        "4. Call inspect({clips:true, detail:true, graph:true}) for clip ids, graph wiring, "
        "decks, fader, and recording.\n"
        "5. Call capture() for a JPEG still of program output (use to verify a take).\n"
        "\n"
        "Pinned endpoints (/mcp/sources, /mcp/decks, …) list toolbox ops directly. "
        "catalog, toolbox, and apply are only on /mcp; inspect and capture work on both. "
        "Toolbox ops may also be called by name directly on /mcp instead of through apply.\n"
        "\n"
        "Conventions:\n"
        "- Times are seconds. Two fixed decks: Staging (next up, shown left) and Live (on air, shown\n"
        "  right). Transition progress 0 = Live, 100 = Staging; a take animates it to 100, then Staging\n"
        "  content becomes Live and progress resets to 0.\n"
        "- The show is a list of scenes, each with its own graph. Staging and Live hold scenes; stage_scene\n"
        "  puts one on Staging, take or cut (or set_transition_progress) brings it on air. Graph and\n"
        "  source ops act on the edited scene (enter_scene).\n"
        "- Identify clips by id from inspect({clips:true}) (edited scene). Clip ops never fall back to\n"
        "  the current deck assignment — pass clip every time.\n"
        "- Process nodes sit on the blue video chain: Input → Process → Output (or Layer).\n"
        "  add_process_node does not wire; call connect({from, to}). list_nodes for ids.\n"
        "- Shader inputs are add_source({kind:\"shader\", code}). Process effects are graph ops.\n"
        "- Every op returns {ok:true, …} or {ok:false, error:<code>, detail:<text>}. Codes:\n"
        "  bad_args, not_found, type_mismatch, unknown_op, unknown_toolbox, wrong_endpoint,\n"
        "  wrong_toolbox, apply_failed, capture_failed, conflict.\n"
        "- apply is not atomic: on failure the ops before it stay applied. Check stopped/failed.\n"
        "- There is no MCP undo. Live takes are immediate.\n"
        "\n"
        "Live take pattern:\n"
        "1. add_scene, then add_clip or add_source (they land in the edited scene); connect the clip to Output.\n"
        "2. stage_scene with the scene — the off-air Staging deck.\n"
        "3. capture() to confirm the frame.\n"
        "4. take or cut to bring it on air.\n"
        "\n"
        "Process chain pattern:\n"
        "1. add_source({kind:\"shader\"}) or add_clip — read input id.\n"
        "2. add_process_node({effect:\"crop\"}) — read process id.\n"
        "3. list_nodes — read output id.\n"
        "4. connect({from:input, to:process}) then connect({from:process, to:output}).\n"
        "\n"
        "Toolboxes: sources, decks, transition, panic, output, session, graph.\n");
}

QJsonObject catalogPayload()
{
    struct Box {
        const char *name;
        const char *when;
    };
    static const Box boxes[] = {
        {"sources", "Add, list, rename, and edit input clips (files, text, SVG templates, shaders, cameras)."},
        {"decks", "Stage clips, play/pause/seek the Live and Staging decks."},
        {"transition", "Transition progress, CUT, TAKE, transition look and duration."},
        {"panic", "Emergency program output: blackout, freeze, stay-tuned slate."},
        {"output", "Record program, NDI, virtual camera."},
        {"session", "Save or load a .psm session file."},
        {"graph", "Add process/layer/Switcher nodes and wire the blue video chain."},
    };

    QJsonArray toolboxes;
    for (const Box &box : boxes) {
        QJsonArray opEntries;
        for (const Op &op : ops()) {
            if (qstrcmp(op.toolbox, box.name) == 0) {
                opEntries.append(QJsonObject{
                    {QStringLiteral("name"), QString::fromUtf8(op.name)},
                    {QStringLiteral("when"), QString::fromUtf8(op.when)},
                });
            }
        }
        toolboxes.append(QJsonObject{
            {QStringLiteral("name"), QString::fromUtf8(box.name)},
            {QStringLiteral("when"), QString::fromUtf8(box.when)},
            {QStringLiteral("ops"), opEntries},
        });
    }

    return ok({
        {QStringLiteral("toolboxes"), toolboxes},
        {QStringLiteral("endpoints"), endpointList()},
        {QStringLiteral("units"),
         QJsonObject{{QStringLiteral("time"), QStringLiteral("seconds")},
                     {QStringLiteral("fader"), QStringLiteral("transition progress: 0=Live, 100=Staging")},
                     {QStringLiteral("clipId"), QStringLiteral("node id from inspect")}}},
        {QStringLiteral("workflow"),
         QStringLiteral("catalog → toolbox({name}) → apply({ops:[{tool,args}…]})")},
        {QStringLiteral("hint"),
         QStringLiteral("toolbox({name}) then apply({ops:[{tool,args}…]}) for a batch. "
                        "inspect({clips:true,detail:true,graph:true}) for clip ids and wiring. "
                        "capture() for a program still.")},
        {QStringLiteral("limitations"),
         QJsonArray{
             QStringLiteral("apply is not atomic — on failure the ops before it stay applied; check stopped/failed."),
             QStringLiteral("apply cannot run catalog, toolbox, inspect, capture, or apply; call those directly on /mcp."),
             QStringLiteral("Clip ops need clip — they never fall back to the current deck assignment."),
             QStringLiteral("add_clip / add_source add to the edited scene and do not wire; connect to Output, then stage_scene."),
             QStringLiteral("add_process_node / add_layer_node do not wire; call connect."),
             QStringLiteral("There is no MCP undo. Live takes are immediate."),
             QStringLiteral("Screen and window capture still need an interactive OS picker — they are not MCP-addable."),
         }},
        {QStringLiteral("guide"), agentGuideText()},
    });
}

QJsonObject toolboxPayload(const QString &name)
{
    const QString key = name.trimmed().toLower();
    if (!toolboxNames().contains(key))
        return err("unknown_toolbox",
                   QStringLiteral("Known: %1").arg(toolboxNames().join(QLatin1Char(' '))));

    QJsonArray tools;
    for (const Op &op : ops()) {
        if (key == QLatin1String(op.toolbox))
            tools.append(opTool(op));
    }
    return ok({{QStringLiteral("name"), key}, {QStringLiteral("tools"), tools}});
}

QJsonArray homepageTools()
{
    const QStringList toolboxEnum = toolboxNames();
    QJsonArray tools;
    tools.append(toolDef(QStringLiteral("catalog"),
                         QStringLiteral("When: Start here. Returns toolboxes, per-op when hints, "
                                        "endpoints, units, and workflow (no schemas)."),
                         objectSchema({}), toolAnnotations(true, false, true)));
    tools.append(toolDef(
        QStringLiteral("toolbox"),
        QStringLiteral("When: Load schemas. Returns full JSON schemas for one toolbox's ops. "
                       "Then call those ops via apply."),
        objectSchema({{QStringLiteral("name"), enumProp(QStringLiteral("Toolbox name"), toolboxEnum)}},
                     {QStringLiteral("name")})));
    tools.append(toolDef(
        QStringLiteral("inspect"),
        QStringLiteral(
            "When: Read mixer state. Returns revision, fader (transition progress, 0 = Live, 100 = Staging), decks {live, staging} each {clip, name, playing, time, duration}, transition, panic, recording, "
            "NDI, virtual camera, program size. clips=true adds the clip list. detail=true expands "
            "each clip with kind/path/content. graph=true adds nodes and connections. "
            "diagnostics=true adds the version, system, GPU and recent log as one text block, for "
            "reporting a fault. "
            "since=<revision> returns {unchanged:true, revision} when nothing changed."),
        objectSchema({{QStringLiteral("clips"), boolProp(QStringLiteral("Include the clip list"))},
                      {QStringLiteral("detail"),
                       boolProp(QStringLiteral("Expand clip rows with kind, path, and content fields"))},
                      {QStringLiteral("graph"),
                       boolProp(QStringLiteral("Include process/layer/Switcher/output nodes and connections"))},
                      {QStringLiteral("diagnostics"),
                       boolProp(QStringLiteral("Include version, OS, GPU and the recent log; credentials are removed"))},
                      {QStringLiteral("since"),
                       integerProp(QStringLiteral("Revision from a prior inspect; returns {unchanged:true} when current"))}}),
        toolAnnotations(true, false, true)));
    tools.append(toolDef(
        QStringLiteral("apply"),
        QStringLiteral(
            "When: Mutate. Runs ops in order and stops at the first failure. NOT atomic — ops "
            "before the failure stay applied; the reply is {ok:false, error:\"apply_failed\", "
            "stopped:<index>, failed:<that op's error>, done:[results so far]}. On success: "
            "{ok:true, n, done}. Only toolbox ops go here — catalog, toolbox, inspect, capture, "
            "and apply itself return unknown_op, so call those directly."),
        objectSchema({{QStringLiteral("ops"),
                       arrayProp(objectSchema({{QStringLiteral("tool"),
                                                stringProp(QStringLiteral("Toolbox op name, e.g. stage"))},
                                               {QStringLiteral("args"),
                                                QJsonObject{{QStringLiteral("type"),
                                                             QStringLiteral("object")}}}},
                                              {QStringLiteral("tool")}),
                                 QStringLiteral("Sequential operations"))}},
                     {QStringLiteral("ops")})));
    tools.append(toolDef(
        QStringLiteral("capture"),
        QStringLiteral(
            "When: Verify visually. JPEG still of program output, scaled to a 1280px long edge, "
            "plus {w, h, full}. full=true instead writes a full-resolution PNG next to recordings "
            "and returns its path. Cannot be used inside apply."),
        objectSchema({{QStringLiteral("full"),
                       boolProp(QStringLiteral("Full-res PNG on disk instead of inline JPEG"))}}),
        toolAnnotations(true, false, true)));
    return tools;
}

QJsonArray toolboxDirectTools(const QString &name)
{
    const QString key = name.trimmed().toLower();
    QJsonArray tools;
    for (const Op &op : ops()) {
        if (key == QLatin1String(op.toolbox))
            tools.append(opTool(op));
    }
    return tools;
}

bool isHomepageTool(const QString &name)
{
    static const QStringList k = {QStringLiteral("catalog"), QStringLiteral("toolbox"),
                                  QStringLiteral("inspect"), QStringLiteral("apply"),
                                  QStringLiteral("capture")};
    return k.contains(name);
}

bool isKnownOp(const QString &name)
{
    for (const Op &op : ops()) {
        if (name == QLatin1String(op.name))
            return true;
    }
    return false;
}

bool isReadOnlyOp(const QString &name)
{
    for (const Op &op : ops()) {
        if (name == QLatin1String(op.name))
            return op.readOnly;
    }
    return false;
}

QString toolboxForOp(const QString &name)
{
    for (const Op &op : ops()) {
        if (name == QLatin1String(op.name))
            return QString::fromUtf8(op.toolbox);
    }
    return {};
}

QString homepageHtml()
{
    const QJsonObject cat = catalogPayload();
    QString body = QStringLiteral(
                       "<!doctype html><meta charset=utf-8><title>Prism MCP</title>"
                       "<body style='font:14px/1.45 system-ui;max-width:42rem;margin:2rem auto;padding:0 1rem'>"
                       "<h1>Prism agent access</h1>"
                       "<p>This mixer is exposing an MCP server on localhost. Any local process with the "
                       "session token can drive decks, transitions, sources, and capture frames.</p>"
                       "<p><strong>Workflow:</strong> %1</p>"
                       "<p>Agents: POST JSON-RPC to <code>/mcp</code> with "
                       "<code>Authorization: Bearer …</code>.</p>"
                       "<h2>Toolboxes</h2><ul>")
                       .arg(cat.value(QStringLiteral("workflow")).toString());
    const QJsonArray boxes = cat.value(QStringLiteral("toolboxes")).toArray();
    for (const QJsonValue &v : boxes) {
        const QJsonObject b = v.toObject();
        QStringList names;
        for (const QJsonValue &op : b.value(QStringLiteral("ops")).toArray())
            names.append(op.toObject().value(QStringLiteral("name")).toString());
        body += QStringLiteral("<li><strong>%1</strong> — %2<br><code>%3</code></li>")
                    .arg(b.value(QStringLiteral("name")).toString(),
                         b.value(QStringLiteral("when")).toString(),
                         names.join(QStringLiteral(", ")));
    }
    QStringList endpointStrings;
    for (const QJsonValue &ep : cat.value(QStringLiteral("endpoints")).toArray())
        endpointStrings.append(QStringLiteral("<code>%1</code>").arg(ep.toString()));
    body += QStringLiteral("</ul><p>Pinned endpoints: %1.</p></body>")
                .arg(endpointStrings.join(QStringLiteral(", ")));
    return body;
}

} // namespace prism::mcp
