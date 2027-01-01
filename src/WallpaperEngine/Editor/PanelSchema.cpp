#include "PanelSchema.h"

#include <algorithm>
#include <map>
#include <sstream>

using nlohmann::json;

namespace WallpaperEngine::Editor::PanelSchema {
namespace {
    // One row per line: kind[:arguments] key label [? condition]. A label is the end of ui_editor_properties_<label>,
    // or with "path." in front of ui_editor_particle_element_path_<label>. @name puts the rows of a shared block in.
    // "curve." in front of a label stands for ui_editor_path_<label>. The arguments of a slider are its ends, a third
    // number is the upper end in a 2D scene; `scene3d` in a condition is true in a 3D scene.
    // Conditions: key, !key, key&bit, !key&bit, key=value, key!=value, key>value, scalar(key), point(key), points(key),
    // joined by && or ||.
    const std::map<std::string, const char*> BLOCKS = {
	{ "orientation", R"(
select:screen=screen,upright=upright,fixed=fixed orientation orientation
vector axis axis ? orientation=fixed||orientation=upright&&!flags&1
flag:1 flags worldspace)" },
	{ "emission", R"(
group - count
number rate rate
flag:2 flags not_more_than_one_per_frame
number duration duration
number delay delay
integer instantaneous instantaneous
flag:4 flags random_periodic_emission
number minperiodicduration min_periodic_duration ? flags&4
number maxperiodicduration max_periodic_duration ? flags&4
number minperiodicdelay min_periodic_delay ? flags&4
number maxperiodicdelay max_periodic_delay ? flags&4
integer maxtoemitperperiod max_to_emit_per_period ? flags&4)" },
	{ "audio", R"(
group - audio_response
select:0=none,1=left,2=right,3=center audioprocessingmode mode
number audioprocessingexponent exponent ? audioprocessingmode>0
vector audioprocessingbounds bounds ? audioprocessingmode>0
intslider:0:15 audioprocessingfrequencystart frequency_min ? audioprocessingmode>0
intslider:0:15 audioprocessingfrequencyend frequency_max ? audioprocessingmode>0)" },
	{ "blend", R"(
group - operator_blending
number blendinstart blend_in_start
number blendinend blend_in_end
number blendoutstart blend_out_start
number blendoutend blend_out_end)" },
	{ "nospeed", "flag:8 disabledinstanceoverrides disable_speed_overrides" },
	{ "nocolor", "flag:4 disabledinstanceoverrides disable_color_overrides" },
	{ "nolifetime", "flag:2 disabledinstanceoverrides disable_lifetime_overrides" },
	{ "nosize", "flag:1 disabledinstanceoverrides disable_size_overrides" },
	{ "stretch", R"(
slider:0:1 start start
slider:0:1 end end)" },
	{ "limit", "select:repeat=repeat,mirror=mirror limitbehavior behavior" },
	{ "gravity", R"(
vector gravity gravity
flag:1 flags worldspace
number gravityspeedlimit gravity_speed_limit
flag:2 flags apply_gravity_only_while_moving
number drag drag)" },
	{ "bounce", R"(
select:bounce=bounce,slide=slide,stop=stop,delete=delete collisionbehavior collision_behavior
number bouncefactor bounce_factor ? collisionbehavior=bounce)" },
	{ "surface", R"(
@bounce
flag:4 flags use_particle_radius)" },
	{ "lockpoint", R"(
flag:1 flags lock_to_control_point
integer controlpoint control_point ? flags&1
flag:2 flags stop_rotation_on_collision)" },
	{ "remap", R"(
select:INPUTS input input
flag:1 flags clamp_input_value
select:INPUTS output output
flag:2 flags clamp_output_to_0_1
select:OPERATIONS operation operation
select:FUNCTIONS transformfunction transform_function
number transforminputscale transform_input_scale ? transformfunction!=none
integer transformoctaves transform_octaves ? transformfunction=fbmnoise
integer inputcontrolpoint0 input_control_point ? point(input)
integer inputcontrolpoint1 input_control_point_second ? points(input)
select:REDUCE inputcomponent input_component ? !scalar(input)&&scalar(output)
select:COMPONENTS inputcomponent input_component ? !scalar(input)&&!scalar(output)
number inputrangemin input_range_min ? scalar(input)
number inputrangemax input_range_max ? scalar(input)
vector inputrangemin input_range_min ? !scalar(input)
vector inputrangemax input_range_max ? !scalar(input)
integer outputcontrolpoint0 output_control_point ? point(output)
integer outputcontrolpoint1 output_control_point_second ? points(output)
select:COMPONENTS outputcomponent output_component ? !scalar(output)
number outputrangemin output_range_min ? scalar(output)
number outputrangemax output_range_max ? scalar(output)
vector outputrangemin output_range_min ? !scalar(output)
vector outputrangemax output_range_max ? !scalar(output))" },
    };

    const std::map<std::string, const char*> OPTION_LISTS = {
	{ "INPUTS",
	  "ui_editor_particle_remap_value_option_ lifetimefraction maxlifetime size opacity speed rotation "
	  "angularspeed "
	  "distancetocontrolpoint distancetocamera positionbetweentwocontrolpoints runtime timeofday "
	  "particlesystemtime "
	  "layertime color position velocity controlpoint deltatocontrolpoint directiontocontrolpoint layerorigin" },
	{ "OPERATIONS", "ui_editor_particle_remap_value_operation_ remap multiply add subtract" },
	{ "FUNCTIONS",
	  "ui_editor_particle_remap_value_transform_function_ none sine square saw triangle simplexnoise fbmnoise" },
	{ "EVENTS",
	  "ui_editor_particle_inherit_value_from_event_option_ setcolor multiplycolor setopacity multiplyopacity "
	  "setcoloropacity multiplycoloropacity setvelocity addvelocity setsize multiplysize setrotation addrotation "
	  "setangularvelocity addangularvelocity" },
	{ "COMPONENTS", "ui_editor_properties_ all x y z" },
	{ "REDUCE", "ui_editor_properties_ all x y z sum average max min" },
    };

    struct Element {
	const char* section;
	const char* name;
	const char* rows;
	const char* defaults;
    };

    const Element
	ELEMENTS
	    [] = {
		{ "general", "", R"(
integer maxcount max_count
number starttime start_time
flag:1 flags worldspace
flag:4 flags perspective
flag:8 flags disable_color_overrides
flag:32 flags disable_count_overrides
flag:64 flags disable_lifetime_overrides
flag:128 flags disable_size_overrides
flag:16 flags disable_speed_overrides
group - animation
select:sequence=sequence,randomframe=random_frame animationmode animation_mode
flag:2 flags no_frame_blending ? animationmode=sequence
number sequencemultiplier sequence_multiplier ? animationmode=sequence)",
		  R"({"maxcount": 128, "starttime": 0, "flags": 0, "animationmode": "sequence", "sequencemultiplier": 1})" },

		{ "renderer", "sprite", "@orientation", R"({"orientation": "screen", "axis": "0 0 1", "flags": 0})" },
		{ "renderer", "spritetrail", R"(
@orientation
number length length
number maxlength max_length
number minlength min_length)",
		  R"({"orientation": "screen", "axis": "0 0 1", "flags": 0, "length": 0.05, "maxlength": 10, "minlength": 0})" },
		{ "renderer", "rope", R"(
@orientation
intslider:0:16 subdivision subdivision
slider:0.1:3 uvscale uv_scale
bool uvsmoothing uv_smoothing ? !uvscrolling
bool uvscrolling uv_scrolling)",
		  R"({"orientation": "screen", "axis": "0 0 1", "flags": 0, "subdivision": 4, "uvsmoothing": true, "uvscrolling": false, "uvscale": 1})" },
		{ "renderer", "ropetrail", R"(
@orientation
number length length
intslider:2:16 segments segments
intslider:0:16 subdivision subdivision
slider:0.1:3 uvscale uv_scale
bool uvscrolling uv_scrolling
bool fadealpha fade_alpha ? uvscrolling
bool fadesize fade_size ? uvscrolling)",
		  R"({"orientation": "screen", "axis": "0 0 1", "flags": 0, "length": 1, "segments": 4, "subdivision": 1, "uvscrolling": false, "uvscale": 1, "fadealpha": false, "fadesize": false})" },

		{ "emitter", "sphererandom", R"(
vector origin offset
vector directions directions
vector sign sign
number cone cone
number distancemin distance_min
number distancemax distance_max
integer controlpoint control_point
@emission
group - speed
number speedmin speed_min
number speedmax speed_max
@audio)",
		  R"({"origin": "0 0 0", "directions": "1 1 0", "sign": "0 0 0", "distancemin": 0, "distancemax": 1, "speedmin": 0, "speedmax": 0, "controlpoint": 0, "cone": 0})" },
		{ "emitter", "boxrandom", R"(
vector origin offset
vector directions directions
vector distancemin distance_min
vector distancemax distance_max
integer controlpoint control_point
@emission
group - speed
number speedmin speed_min
number speedmax speed_max
@audio)",
		  R"({"origin": "0 0 0", "directions": "1 1 1", "distancemin": "0 0 0", "distancemax": "1 1 1", "speedmin": 0, "speedmax": 0, "controlpoint": 0})" },
		{ "emitter", "layerimage", R"(
flag:65536 flags copy_layer_color
flag:131072 flags update_emission_bitmap_periodically
flag:262144 flags inherit_layer_motion
number speedmin speed_min ? flags&262144
number speedmax speed_max ? flags&262144
flag:524288 flags random_offset
vector offsetmin offset_min ? flags&524288
vector offsetmax offset_max ? flags&524288
@emission
@audio)",
		  R"({"flags": 65536, "speedmin": 0.1, "speedmax": 0.2, "offsetmin": "0 0 0", "offsetmax": "0 0 0"})" },
		{ "emitter", "layerpath", R"(
select:false=random,true=sequential sequential path.distribution
@stretch
number exponent exponent ? !sequential
number sequencecount path.sequence_count ? sequential
flag:131072 flags modify_count_with_layer_settings ? sequential
flag:65536 flags restart_with_periodic_emission ? sequential
select:repeat=repeat,mirror=mirror limitbehavior path.sequence_end ? sequential
@emission
group - speed
number speedmin speed_min
number speedmax speed_max
vector direction direction
@audio)",
		  R"({"start": 0, "end": 1, "exponent": 1, "sequencecount": 32, "speedmin": 0, "speedmax": 0, "direction": "1 0 0", "sequential": false, "limitbehavior": "repeat"})" },

		{ "initializer", "lifetimerandom", R"(
number min min
number max max
number exponent exponent
@nolifetime)",
		  R"({"min": 0, "max": 1, "exponent": 1})" },
		{ "initializer", "sizerandom", R"(
number min min
number max max
number exponent exponent
@nosize)",
		  R"({"min": 0.001, "max": 1, "exponent": 1})" },
		{ "initializer", "colorrandom", R"(
color min min
color max max
number exponent exponent
@nocolor)",
		  R"({"min": "0 0 0", "max": "255 255 255", "exponent": 1})" },
		{ "initializer", "hsvcolorrandom", R"(
slider:0:1 huemin hue_min
slider:0:1 huemax hue_max
intslider:1:30 huesteps hue_steps
number saturationmin saturation_min
number saturationmax saturation_max
number valuemin value_min
number valuemax value_max
@nocolor)",
		  R"({"huemin": 0, "huemax": 1, "huesteps": 6, "saturationmin": 0.5, "saturationmax": 1, "valuemin": 0.5, "valuemax": 1})" },
		{ "initializer", "colorlist", R"(
colors colors colors
number huenoise hue_noise
number saturationnoise saturation_noise
number valuenoise value_noise
@nocolor)",
		  R"({"colors": [], "huenoise": 0, "saturationnoise": 0, "valuenoise": 0})" },
		{ "initializer", "alpharandom", R"(
number min min
number max max
number exponent exponent)",
		  R"({"min": 0.05, "max": 1, "exponent": 1})" },
		{ "initializer", "velocityrandom", R"(
vector min speed_min
vector max speed_max
number exponent exponent
@nospeed)",
		  R"({"min": "-1 -1 -1", "max": "1 1 1", "exponent": 1})" },
		{ "initializer", "inheritcontrolpointvelocity", R"(
number min speed_min
number max speed_max
@nospeed
integer controlpoint control_point)",
		  R"({"min": 0.1, "max": 0.2, "controlpoint": 0})" },
		{ "initializer", "turbulentvelocityrandom", R"(
number scale scale
number timescale noise_speed
number offset offset
number speedmin speed_min
number speedmax speed_max
@nospeed
number phasemin phase_min
number phasemax phase_max
vector forward forward
vector right normal
@audio)",
		  R"({"speedmin": 0.5, "speedmax": 1, "phasemin": 0, "phasemax": 0.1, "timescale": 1, "scale": 1, "offset": 0, "forward": "0 1 0", "right": "0 0 1"})" },
		{ "initializer", "rotationrandom", R"(
angles min min
angles max max)",
		  R"({"min": "0 0 0", "max": "0 0 6.28318530717", "exponent": 1})" },
		{ "initializer", "positionoffsetrandom", R"(
vector directions directions
vector sign sign
number distance distance
integer octaves octaves
number scale noise_scale
number timescale noise_speed)",
		  R"({"directions": "1 1 1", "sign": "0 0 0", "scale": 1, "distance": 0.1, "timescale": 1, "octaves": 6})" },
		{ "initializer", "angularvelocityrandom", R"(
vector min speed_min
vector max speed_max)",
		  R"({"min": "0 0 -5", "max": "0 0 5", "exponent": 1})" },
		{ "initializer", "mapsequencearoundcontrolpoint", R"(
number count count
flag:1 flags modify_count_with_layer_settings
flag:2 flags restart_with_periodic_emission
vector bounds bounds
vector axis axis
vector speedmin speed_min
vector speedmax speed_max
@nospeed
@limit)",
		  R"({"count": 32, "bounds": "0 1", "speedmin": "0 0 0", "speedmax": "0 0 0", "axis": "0 0 1", "limitbehavior": "repeat", "flags": 0})" },
		{ "initializer", "mapsequencebetweencontrolpoints", R"(
number count count
flag:16 flags modify_count_with_layer_settings
flag:32 flags restart_with_periodic_emission
vector bounds bounds
@limit
integer controlpointstart control_point_start
integer controlpointend control_point_end
flag:1 flags reduce_outer_positions
flag:2 flags reduce_outer_velocities
flag:4 flags reduce_outer_sizes
slider:0:1 sizereductionamount size_reduction_amount ? flags&4
flag:8 flags enable_arc
slider:-1:1 arcamount arc_amount ? flags&8
vector arcdirection arc_direction ? flags&8)",
		  R"({"count": 32, "bounds": "0 1", "limitbehavior": "repeat", "controlpointstart": 0, "controlpointend": 1, "flags": 0, "arcamount": 0.3, "arcdirection": "0 1 0", "sizereductionamount": 0.9})" },
		{ "initializer", "remapinitialvalue", "@remap",
		  R"({"operation": "multiply", "input": "maxlifetime", "output": "size", "inputcomponent": "all", "outputcomponent": "all", "inputrangemin": 0, "inputrangemax": 1, "outputrangemin": 0, "outputrangemax": 1, "inputcontrolpoint0": 0, "inputcontrolpoint1": 1, "outputcontrolpoint0": 0, "outputcontrolpoint1": 1, "transformfunction": "none", "transforminputscale": 2, "transformoctaves": 3, "flags": 1})" },
		{ "initializer", "inheritinitialvaluefromevent", "select:EVENTS input input",
		  R"({"input": "setcolor"})" },

		{ "operator", "movement", R"(
@gravity
@nospeed)",
		  R"({"gravity": "0 0 0", "drag": 0, "flags": 0, "gravityspeedlimit": 0})" },
		{ "operator", "movementpath", R"(
select:0=path.exact,1=path.additive mode mode
select:0=path.distance_speed,1=path.progress_speed,2=path.lifetime travelmode path.travel
@stretch
number speedmin speed_min ? travelmode!=2
number speedmax speed_max ? travelmode!=2
number laps path.laps ? travelmode=2
select:0=path.auto,1=stop,2=repeat,3=mirror,4=delete,5=path.release endbehavior path.end_behavior
@gravity
@nospeed)",
		  R"({"gravity": "0 0 0", "drag": 0, "flags": 0, "gravityspeedlimit": 0, "start": 0, "end": 1, "speedmin": 100, "speedmax": 100, "travelmode": 0, "mode": 0, "endbehavior": 0, "laps": 1})" },
		{ "operator", "angularmovement", R"(
vector force force
number drag drag
@nospeed
@blend)",
		  R"({"force": "0 0 0", "drag": 0})" },
		{ "operator", "alphafade", R"(
number fadeintime fade_in_time
number fadeouttime fade_out_time)",
		  R"({"fadeintime": 0.5, "fadeouttime": 0.5})" },
		{ "operator", "sizechange", R"(
number startvalue start_value
number endvalue end_value
number starttime start_time
number endtime end_time
@nosize)",
		  R"({"startvalue": 1, "endvalue": 0, "starttime": 0, "endtime": 1})" },
		{ "operator", "colorchange", R"(
color startvalue start_value
color endvalue end_value
number starttime start_time
number endtime end_time
@nocolor)",
		  R"({"startvalue": "1 1 1", "endvalue": "0 0 0", "starttime": 0, "endtime": 1})" },
		{ "operator", "alphachange", R"(
number startvalue start_value
number endvalue end_value
number starttime start_time
number endtime end_time)",
		  R"({"startvalue": 1, "endvalue": 0, "starttime": 0, "endtime": 1})" },
		{ "operator", "oscillateposition", R"(
vector mask mask
number frequencymin frequency_min
number frequencymax frequency_max
number scalemin scale_min
number scalemax scale_max
number phasemin phase_min
number phasemax phase_max
@nospeed
bool onlywhenmoving only_oscillate_while_moving
@blend)",
		  R"({"onlywhenmoving": false, "mask": "1 1 0", "frequencymin": 1, "frequencymax": 5, "scalemin": 0, "scalemax": 0.5, "phasemin": 0, "phasemax": 6.283185})" },
		{ "operator", "oscillatealpha", R"(
number frequencymin frequency_min
number frequencymax frequency_max
number scalemin scale_min
number scalemax scale_max
number phasemin phase_min
number phasemax phase_max)",
		  R"({"frequencymin": 1, "frequencymax": 10, "scalemin": 0, "scalemax": 1, "phasemin": 0, "phasemax": 6.283185})" },
		{ "operator", "oscillatesize", R"(
number frequencymin frequency_min
number frequencymax frequency_max
number scalemin scale_min
number scalemax scale_max
number phasemin phase_min
number phasemax phase_max)",
		  R"({"frequencymin": 1, "frequencymax": 10, "scalemin": 0.8, "scalemax": 1.2, "phasemin": 0, "phasemax": 6.283185})" },
		{ "operator", "controlpointattract", R"(
flag:4 flags use_cursor_ray
vector offset offset ? !flags&4
number scale scale
number threshold distance
integer controlpoint control_point ? !flags&4
number maxdownwardspeed maximum_downward_speed ? flags&4
number lift lift ? flags&4
flag:2 flags reduce_velocity_near_center
flag:1 flags delete_particles_in_center
number deletethreshold deletion_threshold ? flags&1
@nospeed
@blend)",
		  R"({"offset": "0 0 0", "scale": 20, "threshold": 5, "deletethreshold": 0.5, "controlpoint": 0, "flags": 2, "maxdownwardspeed": 0, "lift": 0})" },
		{ "operator", "maintaindistancetocontrolpoint", R"(
integer controlpoint control_point
number distance distance
number variablestrength variable_strength
@blend)",
		  R"({"distance": 1, "controlpoint": 0, "variablestrength": 0})" },
		{ "operator", "maintaindistancebetweencontrolpoints", R"(
integer controlpointstart control_point_start
integer controlpointend control_point_end
@blend)",
		  R"({"controlpointstart": 0, "controlpointend": 1})" },
		{ "operator", "reducemovementnearcontrolpoint", R"(
integer controlpoint control_point
number distanceinner distance_inner
number distanceouter distance_outer
number reductioninner reduction_inner
number reductionouter reduction_outer
@blend)",
		  R"({"controlpoint": 0, "distanceinner": 0.5, "distanceouter": 1, "reductioninner": 100, "reductionouter": 0})" },
		{ "operator", "turbulence", R"(
number timescale noise_speed
number scale noise_scale
vector mask mask
number speedmin speed_min
number speedmax speed_max
number phasemin phase_min
number phasemax phase_max
@nospeed
@blend
@audio)",
		  R"({"timescale": 1, "mask": "1 1 1", "scale": 0.5, "speedmin": 1, "speedmax": 5, "phasemin": 0, "phasemax": 0})" },
		{ "operator", "vortex", R"(
vector offset offset
vector axis axis
number distanceinner distance_inner
number distanceouter distance_outer
number speedinner speed_inner
number speedouter speed_outer
flag:1 flags infinite_axis
@nospeed
integer controlpoint control_point
@audio)",
		  R"({"offset": "0 0 0", "axis": "0 0 1", "distanceinner": 1, "distanceouter": 2, "speedinner": 1, "speedouter": 0, "controlpoint": 0, "flags": 0})" },
		{ "operator", "vortex_v2", R"(
vector axis axis
flag:4 flags ring_shape
number distanceinner distance_inner ? !flags&4
number distanceouter distance_outer ? !flags&4
number ringradius ring_radius ? flags&4
number ringwidth ring_width ? flags&4
number ringpulldistance ring_pull_distance ? flags&4
number ringpullforce ring_pull_force ? flags&4
number speedinner speed_inner
number speedouter speed_outer
@nospeed
flag:1 flags infinite_axis
integer controlpoint control_point
flag:2 flags maintain_distance_to_center
number centerforce center_force ? flags&2
@blend
@audio)",
		  R"({"axis": "0 0 1", "distanceinner": 1, "distanceouter": 2, "speedinner": 1, "speedouter": 0, "centerforce": 1, "controlpoint": 0, "flags": 0, "ringradius": 1, "ringpulldistance": 0.25, "ringpullforce": 0.05, "ringwidth": 0.2})" },
		{ "operator", "boids", R"(
number neighborthreshold neighbor_threshold
number separationthreshold separation_threshold
number separationfactor separation_factor
number cohesionfactor cohesion_factor
number alignmentfactor alignment_factor
flag:1 flags clamp_speed
number maxspeed max_speed)",
		  R"({"separationthreshold": 0.02, "neighborthreshold": 0.2, "maxspeed": 1, "separationfactor": 15, "alignmentfactor": 1, "cohesionfactor": 2, "flags": 1})" },
		{ "operator", "capvelocity", "number maxspeed max_speed", R"({"maxspeed": 1})" },
		{ "operator", "remapvalue", R"(
@remap
@blend)",
		  R"({"operation": "multiply", "input": "lifetimefraction", "output": "size", "inputcomponent": "all", "outputcomponent": "all", "inputrangemin": 0, "inputrangemax": 1, "outputrangemin": 0, "outputrangemax": 1, "inputcontrolpoint0": 0, "inputcontrolpoint1": 1, "outputcontrolpoint0": 0, "outputcontrolpoint1": 1, "transformfunction": "none", "transforminputscale": 2, "transformoctaves": 3, "flags": 1})" },
		{ "operator", "inheritvaluefromevent", R"(
select:EVENTS input input
@blend)",
		  R"({"input": "setcoloropacity"})" },
		{ "operator", "collisionplane", R"(
vector plane plane
number distance distance
@surface
@lockpoint)",
		  R"({"plane": "0 1 0", "distance": 0})" },
		{ "operator", "collisionsphere", R"(
vector origin origin
number radius radius
@surface
@lockpoint)",
		  R"({"origin": "0 0 0", "radius": 1})" },
		{ "operator", "collisionbox", "@bounce", "{}" },
		{ "operator", "collisionbounds", "@bounce", "{}" },
		{ "operator", "collisionquad", R"(
vector origin origin
vector plane plane
vector forward forward
vector size size
@surface
@lockpoint)",
		  R"({"origin": "0 0 0", "plane": "0 1 0", "forward": "0 0 1", "size": "1 1"})" },
		{ "operator", "collisionmodel", "@bounce", "{}" },
		{ "operator", "collisionmodelstatic", R"(
@surface
select:precise=precise,medium=medium,coarse=coarse collisionprecision collision_precision
flag:8 flags check_cursor_particles ? collisionprecision!=precise
flag:2 flags stop_rotation_on_collision)",
		  R"({"collisionprecision": "precise"})" },
		{ "operator", "forcepath", R"(
number strength path.tangent_strength
number attraction path.attraction
number damping path.damping
number radius path.radius
@stretch
@nospeed)",
		  R"({"strength": 10, "attraction": 10, "damping": 0, "radius": 0, "start": 0, "end": 1})" },

		{ "controlpoint", "", R"(
vector offset offset
angles angles angles
flag:1 flags lock_to_pointer
flag:2 flags worldspace
flag:16 flags hide_gizmo_in_editor
flag:4 flags copy_from_parent
flag:8 flags raw_value ? flags&4
integer parentcontrolpoint parent_control_point_index ? flags&4)",
		  R"({"offset": "0 0 0", "angles": "0 0 0", "flags": 0, "parentcontrolpoint": 0})" },
		{ "children", "", R"(
select:static=static,eventfollow=event_follow,eventspawn=event_spawn,eventdeath=event_death type type
vector origin offset
angles angles angles
vector scale scale
integer maxcount max_count ? type!=static
number probability probability ? type!=static
flag:1 flags set_control_points
integer controlpointstartindex set_control_point_start_index ? flags&1
flag:2 flags restart_with_periodic_emission)",
		  R"({"origin": "0 0 0", "angles": "0 0 0", "scale": "1 1 1", "probability": 1, "maxcount": 10, "type": "static", "controlpointstartindex": 0, "flags": 0})" },

		{ "layer", "light", R"(
color color color
slider:0:25 intensity intensity
slider:1:30:2048 radius radius ? light!=ldirectional
slider:0.1:4 exponent falloff ? light!=ldirectional
slider:0:179 innercone inner_cone ? light=lspot&&!usecookie
slider:0:179 outercone outer_cone ? light=lspot
vector controlpoint control_point ? light=ltube
bool castshadow cast_shadow ? light!=ltube
slider:0.5:400:4000 cascadedistance0 cascade_distance_0 ? castshadow&&light=ldirectional
slider:0.5:400:4000 cascadedistance1 cascade_distance_1 ? castshadow&&light=ldirectional
slider:0.5:400:4000 cascadedistance2 cascade_distance_2 ? castshadow&&light=ldirectional
slider:0:1 lightsourcesize light_source_size ? castshadow&&light=lpoint
bool usecookie project_texture ? light=lspot
bool castvolumetrics cast_volumetrics ? light!=ltube
slider:0:2 density volumetrics_thickness ? light!=ltube&&castvolumetrics
slider:0:2 volumetricsscattering volumetrics_brightness ? light!=ltube&&castvolumetrics
slider:0:4 volumetricsexponent volumetrics_falloff ? castvolumetrics&&light=lpoint||castvolumetrics&&light=lspot
slider:1:400:4000 distance distance ? light=ldirectional&&castvolumetrics)",
		  R"({"color": "1 1 1", "intensity": 1, "radius": 1, "exponent": 2, "innercone": 20, "outercone": 30, "controlpoint": "2 0 0", "castshadow": false, "cascadedistance0": 3, "cascadedistance1": 10, "cascadedistance2": 100, "lightsourcesize": 0, "usecookie": false, "castvolumetrics": false, "density": 2, "volumetricsscattering": 0.5, "volumetricsexponent": 1, "distance": 100})" },
		{ "layer", "text", R"(
color color color
slider:0:10 brightness hdr_brightness
slider:0:1 alpha opacity
bool opaquebackground opaque_background
color backgroundcolor background_color ? opaquebackground
slider:0:10 backgroundbrightness hdr_background_brightness ? opaquebackground
intslider:1:96 pointsize point_size
group - font_effects
bool msdf smooth_font_scaling
bool outline outline
slider:1:32 outlinethickness outline_thickness ? outline
color outlinecolor outline_color ? outline
bool blur blur
slider:1:32 blursize blur_size ? blur
bool dropshadow drop_shadow
slider:1:32 dropshadowsize drop_shadow_size ? dropshadow
slider:0:2 dropshadowopacity drop_shadow_opacity ? dropshadow
vector dropshadowoffset drop_shadow_offset ? dropshadow
color dropshadowcolor drop_shadow_color ? dropshadow
group - alignment
bool limitwidth limit_width
intslider:10:1000 maxwidth max_width ? limitwidth
bool blockalign justify_text ? limitwidth
bool limitrows limit_rows
intslider:1:16 maxrows max_rows ? limitrows
bool limituseellipsis overflow_ellipsis ? limitrows
select:enabled=enabled,disabled=disabled depthtest depth_test ? scene3d)",
		  R"({"color": "1 1 1", "brightness": 1, "alpha": 1, "opaquebackground": false, "backgroundcolor": "0 0 0", "backgroundbrightness": 1, "pointsize": 32, "msdf": false, "outline": false, "outlinethickness": 4, "outlinecolor": "0 0 0", "blur": false, "blursize": 6, "dropshadow": false, "dropshadowsize": 6, "dropshadowopacity": 1, "dropshadowoffset": "4 4", "dropshadowcolor": "0 0 0", "limitwidth": false, "maxwidth": 500, "blockalign": false, "limitrows": false, "maxrows": 1, "limituseellipsis": false, "depthtest": "enabled"})" },
		{ "layer", "sound", R"(
select:loop=loop,random=random,single=single playbackmode mode
slider:0:1 volume volume
slider:0:120 mintime mintime ? playbackmode=random
slider:0:120 maxtime maxtime ? playbackmode=random
group - playback
bool muteineditor mute_in_editor
bool startsilent start_silent
bool spatialization spatialization
slider:0.01:10:1 mindistance audio_attenuation_start_distance ? spatialization
slider:1:10:100 attenuation attenuation ? spatialization)",
		  R"({"playbackmode": "loop", "volume": 1, "mintime": 1, "maxtime": 5, "muteineditor": false, "startsilent": false, "spatialization": false, "mindistance": 1, "attenuation": 1})" },
		{ "layer", "camera", R"(
group - behavior
bool repeatsequence repeat_sequence
bool disableaftercompletion disable_after_completion
bool backgroundplay play_paths_regardless_of_priority)",
		  R"({"repeatsequence": true, "disableaftercompletion": false, "backgroundplay": true})" },
		{ "layer", "sprite", R"(
slider:0.01:50 size sprite_size
select:0=screen_aligned,1=cylindrical,2=fixed orientation orientation
vector pivot alignment
bool worldspace worldspace ? orientation!=0
vector axis billboard_axis ? orientation!=0
slider:-180:180 rotation rotation # orientation=1
bool camerarelative camera_relative
bool orienttowardsscreencenter orient_towards_screen_center # orientation!=0
bool occlusion occlusion
slider:0.1:5 occlusiontestscale occlusion_test_scale ? occlusion
color color tint_color
slider:0:10 brightness hdr_brightness ? hdr
slider:0:1 alpha opacity)",
		  R"({"size": 1, "orientation": 0, "pivot": "0.5 0.5", "worldspace": true, "axis": "0 1 0", "rotation": 0, "camerarelative": false, "orienttowardsscreencenter": false, "occlusion": true, "occlusiontestscale": 2, "color": "1 1 1", "brightness": 1, "alpha": 1})" },
		{ "layer", "sort", "intslider:-1000:1000:1000:100 sortorder sort_group ? sorted",
		  R"({"sortorder": 0})" },
		{ "layer", "path", "select:0=low,1=normal,2=high pathquality curve.quality", R"({"pathquality": 1})" },
		{ "layer", "follow", R"(
bool pathfollow curve.enabled
slider:0:1 pathprogress curve.progress ? pathfollow
bool pathalign curve.align ? pathfollow)",
		  R"({"pathfollow": false, "pathprogress": 0, "pathalign": false})" },
		{ "layer", "deform", R"(
bool pathdeform curve.deformation_enabled
select:0=curve.deformation_fixed,1=curve.deformation_stretch,2=curve.deformation_reveal pathdeformmode mode ? pathdeform&&!text
select:0=curve.deformation_fixed,1=curve.deformation_stretch,2=curve.deformation_reveal,3=curve.deformation_characters,4=curve.deformation_words pathdeformmode mode ? pathdeform&&text
select:1=curve.deformation_camera_facing,0=curve.deformation_path_plane pathdeformorientation orientation ? pathdeform&&scene3d
slider:0:1 pathdeformprogress curve.progress ? pathdeform
bool pathdeformalignstart curve.align_start ? pathdeform&&pathdeformmode=0||pathdeform&&pathdeformmode>2
bool pathdeformalignend curve.align_end ? pathdeform&&pathdeformmode=0||pathdeform&&pathdeformmode>2
bool pathdeformalign curve.align ? pathdeform&&pathdeformmode>2
slider:0:10:2048 pathdeformwidth width ? pathdeform&&!pathdeformmode>2
slider:0:10:2048 pathdeformlength length ? pathdeform&&pathdeformmode=0
slider:0:512 pathdeformfeather curve.deformation_feather ? pathdeform&&pathdeformmode=2)",
		  R"({"pathdeform": false, "pathdeformmode": 0, "pathdeformorientation": 0, "pathdeformprogress": 1, "pathdeformalignstart": true, "pathdeformalignend": true, "pathdeformalign": true, "pathdeformwidth": 0, "pathdeformlength": 0, "pathdeformfeather": 0})" },
	    };

    // what the original takes instead in a 2D scene, whose units are pixels
    const std::map<std::string, const char*> FLAT_DEFAULTS = {
	{ "emitter.sphererandom", R"({"distancemax": 256})" },
	{ "emitter.boxrandom", R"({"distancemax": "256 256 0", "directions": "1 1 0"})" },
	{ "emitter.layerimage", R"({"offsetmin": "-5 -5 0", "offsetmax": "5 5 0"})" },
	{ "initializer.sizerandom", R"({"min": 5, "max": 50})" },
	{ "initializer.velocityrandom", R"({"min": "-32 -32 0", "max": "32 32 0"})" },
	{ "initializer.turbulentvelocityrandom", R"({"speedmin": 100, "speedmax": 250})" },
	{ "initializer.positionoffsetrandom", R"({"directions": "1 1 0", "scale": 0.001, "distance": 100})" },
	{ "operator.oscillateposition", R"({"scalemax": 10})" },
	{ "operator.controlpointattract", R"({"scale": 512, "threshold": 512, "deletethreshold": 15})" },
	{ "operator.maintaindistancetocontrolpoint", R"({"distance": 200})" },
	{ "operator.reducemovementnearcontrolpoint", R"({"distanceinner": 100, "distanceouter": 350})" },
	{ "operator.turbulence",
	  R"({"timescale": 20, "mask": "1 1 0", "scale": 0.01, "speedmin": 500, "speedmax": 1000})" },
	{ "operator.vortex", R"({"distanceinner": 500, "distanceouter": 650, "speedinner": 2500})" },
	{ "operator.vortex_v2",
	  R"({"distanceinner": 500, "distanceouter": 650, "speedinner": 2500, "ringradius": 300, "ringpulldistance": 50, "ringpullforce": 10, "ringwidth": 50})" },
	{ "operator.boids", R"({"separationthreshold": 20, "neighborthreshold": 50, "maxspeed": 500})" },
	{ "operator.capvelocity", R"({"maxspeed": 100})" },
	{ "operator.collisionplane", R"({"distance": -150})" },
	{ "operator.collisionsphere", R"({"origin": "0 -200 0", "radius": 50})" },
	{ "operator.collisionquad", R"({"origin": "0 -150 0", "size": "200 200"})" },
    };

    const json EMITTER_DEFAULTS = { { "rate", 10 },
				    { "duration", 0 },
				    { "delay", 0 },
				    { "instantaneous", 0 },
				    { "minperiodicduration", 2 },
				    { "maxperiodicduration", 3 },
				    { "minperiodicdelay", 1 },
				    { "maxperiodicdelay", 2 },
				    { "maxtoemitperperiod", 0 },
				    { "flags", 0 } };
    const json COLLISION_DEFAULTS
	= { { "bouncefactor", 0.5 }, { "collisionbehavior", "bounce" }, { "flags", 0 }, { "controlpoint", 0 } };
    const json BLEND_DEFAULTS
	= { { "blendinstart", 0 }, { "blendinend", 0 }, { "blendoutstart", 1 }, { "blendoutend", 1 } };
    const json AUDIO_DEFAULTS = { { "audioprocessingmode", 0 },
				  { "audioprocessingexponent", 2 },
				  { "audioprocessingbounds", "0.8 1" },
				  { "audioprocessingfrequencystart", 0 },
				  { "audioprocessingfrequencyend", 1 } };

    std::string labelOf (const std::string& text) {
	if (text.starts_with ("path.")) {
	    return "ui_editor_particle_element_path_" + text.substr (5);
	}

	if (text.starts_with ("curve.")) {
	    return "ui_editor_path_" + text.substr (6);
	}

	return "ui_editor_properties_" + text;
    }

    std::vector<std::string> split (const std::string& text, const char separator) {
	std::vector<std::string> parts;
	std::stringstream in (text);

	for (std::string part; std::getline (in, part, separator);) {
	    parts.push_back (part);
	}

	return parts;
    }

    Kind kindOf (const std::string& name) {
	static const std::map<std::string, Kind> kinds = { { "group", Kind::Group },
							   { "number", Kind::Number },
							   { "integer", Kind::Integer },
							   { "slider", Kind::Slider },
							   { "intslider", Kind::IntegerSlider },
							   { "vector", Kind::Vector },
							   { "angles", Kind::Angles },
							   { "color", Kind::Color },
							   { "bool", Kind::Bool },
							   { "flag", Kind::Flag },
							   { "select", Kind::Select },
							   { "colors", Kind::Colors } };

	return kinds.at (name);
    }

    void parseOptions (Row& row, const std::string& text) {
	if (const auto list = OPTION_LISTS.find (text); list != OPTION_LISTS.end ()) {
	    std::stringstream in (list->second);
	    std::string prefix;

	    in >> prefix;

	    for (std::string value; in >> value;) {
		row.options.emplace_back (
		    value,
		    value.size () == 1 ? std::string (1, static_cast<char> (value[0] - 'a' + 'A')) : prefix + value
		);
	    }

	    return;
	}

	for (const std::string& option : split (text, ',')) {
	    const size_t equals = option.find ('=');
	    const std::string value = option.substr (0, equals);
	    const json parsed = json::parse (value, nullptr, false);

	    row.options.emplace_back (
		parsed.is_discarded () ? json (value) : parsed, labelOf (option.substr (equals + 1))
	    );
	}
    }

    void parseRows (const char* text, std::vector<Row>& rows) {
	std::stringstream in (text);

	for (std::string line; std::getline (in, line);) {
	    if (line.empty ()) {
		continue;
	    }

	    if (line[0] == '@') {
		parseRows (BLOCKS.at (line.substr (1)), rows);
		continue;
	    }

	    Row row;

	    if (const size_t hash = line.find (" # "); hash != std::string::npos) {
		row.lock = line.substr (hash + 3);
		line.resize (hash);
	    }

	    if (const size_t question = line.find (" ? "); question != std::string::npos) {
		row.condition = line.substr (question + 3);
		line.resize (question);
	    }

	    std::stringstream words (line);
	    std::string kind;
	    std::string label;

	    words >> kind >> row.key >> label;
	    row.label = labelOf (label);

	    const size_t colon = kind.find (':');
	    const std::string arguments = colon == std::string::npos ? std::string () : kind.substr (colon + 1);

	    row.kind = kindOf (kind.substr (0, colon));

	    if (row.kind == Kind::Group) {
		row.key.clear ();
	    } else if (row.kind == Kind::Flag) {
		row.bit = static_cast<uint32_t> (std::stoul (arguments));
	    } else if (row.kind == Kind::Select) {
		parseOptions (row, arguments);
	    } else if (row.kind == Kind::Slider || row.kind == Kind::IntegerSlider) {
		const auto range = split (arguments, ':');

		row.low = std::stod (range[0]);
		row.high = std::stod (range[1]);
		row.highFlat = range.size () > 2 ? std::stod (range[2]) : row.high;
		row.step = range.size () > 3 ? std::stod (range[3]) : 0.0;
	    }

	    rows.push_back (std::move (row));
	}
    }

    struct Parsed {
	std::vector<Row> rows;
	json defaults;
	json flatDefaults;
    };

    const Parsed& parsed (const std::string& section, const std::string& name) {
	static const std::map<std::pair<std::string, std::string>, Parsed> all = [] {
	    std::map<std::pair<std::string, std::string>, Parsed> made;

	    for (const Element& element : ELEMENTS) {
		Parsed& entry = made[{ element.section, element.name }];

		parseRows (element.rows, entry.rows);
		entry.defaults = json::object ();

		const std::string rows = element.rows;

		if (rows.find ("@emission") != std::string::npos) {
		    entry.defaults.update (EMITTER_DEFAULTS);
		}

		if (rows.find ("@surface") != std::string::npos || rows.find ("@bounce") != std::string::npos) {
		    entry.defaults.update (COLLISION_DEFAULTS);
		}

		if (rows.find ("@blend") != std::string::npos) {
		    entry.defaults.update (BLEND_DEFAULTS);
		}

		if (rows.find ("@audio") != std::string::npos) {
		    entry.defaults.update (AUDIO_DEFAULTS);
		}

		entry.defaults.update (json::parse (element.defaults));
		entry.flatDefaults = entry.defaults;

		if (const auto flat = FLAT_DEFAULTS.find (std::string (element.section) + "." + element.name);
		    flat != FLAT_DEFAULTS.end ()) {
		    entry.flatDefaults.update (json::parse (flat->second));
		}
	    }

	    return made;
	}();
	static const Parsed none { {}, json::object (), json::object () };
	const bool named = section != "general" && section != "children" && section != "controlpoint";
	const auto found = all.find ({ section, named ? name : std::string () });

	return found != all.end () ? found->second : none;
    }

    std::string textOf (const json& values, const std::string& key) {
	if (!values.contains (key)) {
	    return {};
	}

	return values[key].is_string () ? values[key].get<std::string> () : values[key].dump ();
    }

    double numberOf (const json& values, const std::string& key) {
	return values.contains (key) && values[key].is_number () ? values[key].get<double> () : 0.0;
    }

    bool isOneOf (const std::string& value, const char* const names) {
	std::stringstream in (names);

	for (std::string name; in >> name;) {
	    if (name == value) {
		return true;
	    }
	}

	return false;
    }

    bool termHolds (std::string term, const json& values) {
	const bool negated = term[0] == '!';

	if (negated) {
	    term.erase (0, 1);
	}

	bool holds = false;

	if (const size_t bracket = term.find ('('); bracket != std::string::npos) {
	    const std::string what = term.substr (0, bracket);
	    const std::string value = textOf (values, term.substr (bracket + 1, term.size () - bracket - 2));

	    if (what == "scalar") {
		holds = isOneOf (
		    value,
		    "lifetimefraction maxlifetime size opacity speed rotation angularspeed distancetocontrolpoint "
		    "distancetocamera positionbetweentwocontrolpoints runtime timeofday particlesystemtime layertime"
		);
	    } else if (what == "point") {
		holds = isOneOf (
		    value,
		    "distancetocontrolpoint positionbetweentwocontrolpoints controlpoint deltatocontrolpoint "
		    "directiontocontrolpoint"
		);
	    } else {
		holds = value == "positionbetweentwocontrolpoints";
	    }
	} else if (const size_t differs = term.find ("!="); differs != std::string::npos) {
	    holds = textOf (values, term.substr (0, differs)) != term.substr (differs + 2);
	} else if (const size_t equals = term.find ('='); equals != std::string::npos) {
	    holds = textOf (values, term.substr (0, equals)) == term.substr (equals + 1);
	} else if (const size_t bit = term.find ('&'); bit != std::string::npos) {
	    const auto flags = static_cast<uint32_t> (static_cast<int64_t> (numberOf (values, term.substr (0, bit))));

	    holds = (flags & std::stoul (term.substr (bit + 1))) != 0;
	} else if (const size_t above = term.find ('>'); above != std::string::npos) {
	    holds = numberOf (values, term.substr (0, above)) > std::stod (term.substr (above + 1));
	} else {
	    holds = values.contains (term)
		&& (values[term].is_boolean () ? values[term].get<bool> () : numberOf (values, term) != 0);
	}

	return holds != negated;
    }

    std::vector<std::string> splitBy (const std::string& text, const std::string& separator) {
	std::vector<std::string> parts;
	size_t from = 0;

	for (size_t at; (at = text.find (separator, from)) != std::string::npos; from = at + separator.size ()) {
	    parts.push_back (text.substr (from, at - from));
	}

	parts.push_back (text.substr (from));

	return parts;
    }

    bool holds (const std::string& condition, const json& values) {
	return std::ranges::any_of (splitBy (condition, "||"), [&values] (const std::string& alternative) {
	    return std::ranges::all_of (splitBy (alternative, "&&"), [&values] (const std::string& term) {
		return termHolds (term, values);
	    });
	});
    }
}

const std::vector<Row>& rowsOf (const std::string& section, const std::string& name) {
    return parsed (section, name).rows;
}

const json& defaultsOf (const std::string& section, const std::string& name, const bool flat) {
    return flat ? parsed (section, name).flatDefaults : parsed (section, name).defaults;
}

bool shown (const Row& row, const json& values) { return row.condition.empty () || holds (row.condition, values); }

bool locked (const Row& row, const json& values) { return !row.lock.empty () && holds (row.lock, values); }

std::vector<std::string> namesOf (const std::string& section) {
    std::vector<std::string> names;

    for (const Element& element : ELEMENTS) {
	if (section == element.section) {
	    names.emplace_back (element.name);
	}
    }

    return names;
}
}
