// zpilot - entry point and deterministic capture driver. The game runs in a
// libdesktop shell: one window, a fixed step, and a canvas it draws on.
#include "Game.h"
#include "Synth.h"

#include <chrono>
#include <cstdio>
#include <filesystem>
#include <format>
#include <memory>
#include <string>
#include <string_view>
#include <vector>

#include <libdesktop/platform.h>
#include <libdesktop/ui.h>
#include <libdesktop/ui/agent.h>
#include <libdesktop/ui/shell.h>

using namespace zp;

namespace
{

	struct Beat
	{
		int frame;
		Key key;
		bool down;
	};

	// A key edge pair posted to the window as real key messages, the way a
	// keyboard delivers them.
	struct Tap
	{
		int frame;
		Key key;
	};

	struct Shot
	{
		int frame;
		const wchar_t* name;
		Mode mode;
		int planet = -1; // any
	};

	constexpr int kWrongShotExit = 100;
	constexpr int kDeepPlanet = 3;
	// The capture runs frames 0 to 1700, the last shot five frames before its end.
	constexpr int kCaptureFrames = 1701;
	// The game steps in sixtieths of a second, in play and in the capture.
	constexpr double kStepsPerSecond = 60.0;
	// Capture shots are this size whatever the window or the screen's scale, so
	// every machine takes the same frames.
	constexpr core::sizei kShotExtent{1600, 900};
	// clang-format off
	const Beat kScript[] = {
		{80, KEY_START, true},    {82, KEY_START, false},
		{150, KEY_START, true},   {152, KEY_START, false},
		{225, KEY_START, true},   {227, KEY_START, false},
		{700, KEY_TRACTOR, true}, {770, KEY_TRACTOR, false},
		{800, KEY_SHIELD, true},  {840, KEY_SHIELD, false},
		{860, KEY_HELP, true},    {862, KEY_HELP, false},
		{900, KEY_HELP, true},    {902, KEY_HELP, false},
		{920, KEY_QUIT, true},    {922, KEY_QUIT, false},
		{930, KEY_QUIT, true},    {932, KEY_QUIT, false},
		{1040, KEY_START, true},  {1042, KEY_START, false},
		{1100, KEY_START, true},  {1102, KEY_START, false},
		{1310, KEY_QUIT, true},   {1312, KEY_QUIT, false},
		{1320, KEY_QUIT, true},   {1322, KEY_QUIT, false},
		{1360, KEY_START, true},  {1362, KEY_START, false},
		{1420, KEY_START, true},  {1422, KEY_START, false},
		{1665, KEY_START, true},  {1667, KEY_START, false},
	};
	// clang-format on

	const Tap kTaps[] = {{1000, KEY_RIGHT}, {1012, KEY_RIGHT}, {1024, KEY_RIGHT}};

	const Shot kShots[] = {
		{70, L"shots/01_title.png", Mode::Title},
		{140, L"shots/02_starmap.png", Mode::Grid},
		{215, L"shots/03_briefing.png", Mode::Briefing},
		{300, L"shots/04_descent.png", Mode::Playing},
		{430, L"shots/05_shaft.png", Mode::Playing},
		{560, L"shots/06_props.png", Mode::Playing},
		{680, L"shots/07_deep.png", Mode::Playing},
		{760, L"shots/08_tractor.png", Mode::Playing},
		{830, L"shots/09_field.png", Mode::Playing},
		{880, L"shots/10_help.png", Mode::Playing},
		{990, L"shots/11_starmap2.png", Mode::Grid},
		{1090, L"shots/12_briefing2.png", Mode::Briefing, kDeepPlanet},
		{1280, L"shots/13_hazards.png", Mode::Playing, kDeepPlanet},
		{1640, L"shots/14_results.png", Mode::Results, kDeepPlanet},
		{1695, L"shots/15_starmap3.png", Mode::Grid, kDeepPlanet},
	};

	bool HasParam(const std::string_view command_line, const std::string_view value)
	{
		for (const auto param : core::split(command_line, true))
			if (core::icmp(param, value) == 0) return true;
		return false;
	}

	// A folder named on the command line, in full: a relative one is found from where the game runs.
	core::folder_path FullFolder(const std::string_view named)
	{
		std::error_code error;
		const auto full = std::filesystem::absolute(std::filesystem::path(std::u8string(named.begin(), named.end())),
		                                            error);
		if (error) return platform::current_directory().combine(named);
		const auto utf8 = full.lexically_normal().u8string();
		return core::folder_path(std::string(utf8.begin(), utf8.end()));
	}

	class Application final : public ui::shell
	{
	public:
		Application() : shell(Options()), input_(keys()) {}

		static ui::shell_options Options()
		{
			ui::shell_options options;
			options.title = "zpilot";
			options.client_size = {1600, 900};
			options.minimum_client = {320, 240};
			options.gpu = true;
			options.steps_per_second = kStepsPerSecond;
			// Black behind the canvas, so a resize never flashes the default grey.
			options.colors = render::color_style{};
			return options;
		}

		// -mcp serves the window to an agent, out of sight unless -mcp-ui:visible asks for it, and -tool: calls one
		// of its tools. -profile:<folder> keeps the settings and the pilot's record in that folder instead of the
		// player's own.
		bool parse_command_line(const std::string_view command_line) override
		{
			const auto arguments = platform::command_line_arguments();
			for (size_t i = 1; i < arguments.size(); ++i)
			{
				const auto folder = ProfileSwitch(arguments[i]);
				if (!folder) continue;
				if (folder->empty())
				{
					// No window opens: the run ends at once, as a console run does, with the reason on stderr.
					profileRefused_ = true;
					return true;
				}
				profile_ = FullFolder(*folder);
			}
			if (!profile_.is_empty()) platform::use_settings_folder(profile_);
			const bool console = serve_agent(command_line);
			if (agent()) add_agent_tools(*agent());
			return console;
		}

		core::mcp::server_info agent_info() override
		{
			return {.name = "zpilot",
			        .version = "1.0.0",
			        .instructions =
			            "zpilot is a 60 Hz 2D gravity-and-thrust cave-flying game with 35 procedural planets, rigid "
			            "body props, tethered orb extraction and reactor strikes. Use planet_list to see all 35 "
			            "planets and records, planet_start to launch an unlocked planet (pausing ready to fly), "
			            "fly_step to step physics deterministically for N frames with flight controls held (pausing "
			            "between calls so the ship never crashes while thinking), fly_state to read ship/orb/factory/"
			            "clearance/nearby hazard telemetry, game_control to pause/mute/restart/show manual, and "
			            "screenshot (with -mcp-allow:capture) to see the cavern."};
		}

		std::vector<std::pair<std::string, std::string>> agent_help() override
		{
			return {
				{"overview",
			     "Flying zpilot over MCP:\n"
			     "- planet_list lists all 35 planets (1..35) with archetype, gravity, unlock status and best score.\n"
			     "- planet_start launches an unlocked planet (1..35) into Playing or Briefing (pause_after=true by "
			     "default), or returns to the star map (screen='grid').\n"
			     "- fly_step advances N fixed 60 Hz frames (1..300, default 10) holding any combination of left, right, "
			     "thrust, retro, fire, tractor, shield and slow_mo, then pauses cleanly and returns full telemetry.\n"
			     "- fly_state reads ship position/velocity/angle/wall_clearance, orb position/attached/delivered, "
			     "factory position/hits, escape_y, live counts and nearby hazards/fuel/relics.\n"
			     "- game_control sets pause, mute, manual, or restarts the current planet."},
				{"controls",
			     "Flight inputs for fly_step (or ui_input): left/right rotate (A/D), thrust drives forward (W), "
			     "retro brakes (S), fire shoots (Space), tractor grapples the orb (E), shield overcharges (Q), "
			     "slow_mo dilates time (F). Sessions stay muted unless unmuted via game_control or F3, and save no "
			     "progress unless started with -profile:<folder>."},
			};
		}

		void add_agent_tools(ui::agent_host& host)
		{
			const auto telemetry_result = [this]
			{
				core::json::writer json;
				json.object();
				auto text = ready_ ? game_.DescribeTelemetry(json) : std::string("Not initialised yet");
				json.end_object();
				return core::mcp::structured_result(std::move(text), json.str());
			};

			{
				core::mcp::tool t;
				t.name = "planet_list";
				t.title = "List all 35 planets and progress";
				t.description =
					"Lists all 35 procedural planets (1..35) with name, archetype, gravity, unlock status, attempts "
					"and best score.";
				t.input_schema = R"json({"type":"object","additionalProperties":false})json";
				t.annotations.read_only = true;
				t.annotations.idempotent = true;
				t.handler = [this](const core::mcp::call_ptr& call)
				{
					if (!ready_) return call->finish(core::mcp::tool_result::error("Game is not ready."));
					core::json::writer json;
					json.object();
					auto text = game_.DescribePlanets(json);
					json.end_object();
					call->finish(core::mcp::structured_result(std::move(text), json.str()));
				};
				host.add(std::move(t), ui::agent_tier::read, true);
			}

			{
				core::mcp::tool t;
				t.name = "planet_start";
				t.title = "Launch a planet or open the star map";
				t.description =
					"Launches an unlocked planet by 1-based number (1..35) into Playing (or Briefing when "
					"briefing=true), paused by default (pause_after=true) for deterministic fly_step play. Pass "
					"screen='grid' to return to the star map.";
				t.input_schema =
					R"json({"type":"object","properties":{"planet":{"type":"integer","minimum":1,"maximum":35,"description":"1-based planet number (1..35)"},"briefing":{"type":"boolean","description":"Show the briefing screen instead of starting flight immediately (default false)"},"pause_after":{"type":"boolean","description":"Pause after launching so the ship waits for fly_step (default true)"},"screen":{"type":"string","enum":["grid"],"description":"Pass 'grid' to return to the star map"}},"additionalProperties":false})json";
				t.handler = [this, telemetry_result](const core::mcp::call_ptr& call)
				{
					if (!ready_) return call->finish(core::mcp::tool_result::error("Game is not ready."));
					if (call->text("screen") == "grid")
					{
						game_.ReturnToGrid();
						frame().invalidate();
						return call->finish(telemetry_result());
					}
					const int planet = static_cast<int>(call->number("planet").value_or(1));
					if (!game_.LaunchPlanet(planet - 1, call->flag("briefing", false), call->flag("pause_after", true)))
					{
						return call->finish(core::mcp::tool_result::error(std::format(
							"Planet {} is locked or out of range: call planet_list to see unlocked planets.", planet)));
					}
					frame().invalidate();
					call->finish(telemetry_result());
				};
				host.add(std::move(t), ui::agent_tier::write, true);
			}

			{
				core::mcp::tool t;
				t.name = "fly_state";
				t.title = "Read flight and cavern telemetry";
				t.description =
					"Returns the current screen, planet, score, fuel, shield, objective, ship pose/velocity/wall "
					"clearance, orb and factory coordinates, live hazard/pickup counts and nearby objects.";
				t.input_schema = R"json({"type":"object","additionalProperties":false})json";
				t.annotations.read_only = true;
				t.handler = [telemetry_result](const core::mcp::call_ptr& call)
				{
					call->finish(telemetry_result());
				};
				host.add(std::move(t), ui::agent_tier::read, true);
			}

			{
				core::mcp::tool t;
				t.name = "fly_step";
				t.title = "Step flight physics deterministically";
				t.description =
					"Advances the 60 Hz flight simulation by an exact number of frames (1..300, default 10) holding "
					"the requested controls, then pauses cleanly (pause_after=true by default) and returns full "
					"flight telemetry.";
				t.input_schema =
					R"json({"type":"object","properties":{"frames":{"type":"integer","minimum":1,"maximum":300,"description":"Number of 60 Hz frames to simulate (default 10)"},"left":{"type":"boolean","description":"Rotate counter-clockwise"},"right":{"type":"boolean","description":"Rotate clockwise"},"thrust":{"type":"boolean","description":"Fire main drive"},"retro":{"type":"boolean","description":"Fire retro thruster"},"fire":{"type":"boolean","description":"Fire cannon"},"tractor":{"type":"boolean","description":"Engage tractor beam"},"shield":{"type":"boolean","description":"Overcharge shield"},"slow_mo":{"type":"boolean","description":"Engage time dilation"},"pause_after":{"type":"boolean","description":"Pause after stepping so the ship waits for the next call (default true)"}},"additionalProperties":false})json";
				t.handler = [this, telemetry_result](const core::mcp::call_ptr& call)
				{
					if (!ready_) return call->finish(core::mcp::tool_result::error("Game is not ready."));
					const int frames = static_cast<int>(call->number("frames").value_or(10));
					const std::pair<const char*, Key> bindings[] = {
						{"left", KEY_LEFT}, {"right", KEY_RIGHT},     {"thrust", KEY_UP},     {"retro", KEY_DOWN},
						{"fire", KEY_FIRE}, {"tractor", KEY_TRACTOR}, {"shield", KEY_SHIELD}, {"slow_mo", KEY_SLOW},
					};
					std::vector<platform::key> pressed;
					for (const auto& [name, k] : bindings)
					{
						if (call->flag(name, false))
						{
							const auto code = Input::Code(k);
							keys().down(code);
							pressed.push_back(code);
						}
					}

					game_.SetPaused(false);
					for (int i = 0; i < frames && !game_.WantsQuit(); ++i)
					{
						Advance(1.0 / kStepsPerSecond);
						keys().next_step();
					}
					for (const auto code : pressed) keys().up(code);
					keys().next_step();
					game_.SetPaused(call->flag("pause_after", true));
					frame().invalidate();
					call->finish(telemetry_result());
				};
				host.add(std::move(t), ui::agent_tier::write, true);
			}

			{
				core::mcp::tool t;
				t.name = "game_control";
				t.title = "Pause, mute, manual or restart";
				t.description =
					"Controls non-flight mission actions: set pause, mute or manual (in-game help overlay), or "
					"restart=true to restart the active planet.";
				t.input_schema =
					R"json({"type":"object","properties":{"pause":{"type":"boolean","description":"Pause or resume the mission"},"mute":{"type":"boolean","description":"Mute or unmute audio"},"manual":{"type":"boolean","description":"Show or hide the in-game flight manual"},"restart":{"type":"boolean","description":"Restart the current planet"}},"additionalProperties":false})json";
				t.handler = [this, telemetry_result](const core::mcp::call_ptr& call)
				{
					if (!ready_) return call->finish(core::mcp::tool_result::error("Game is not ready."));
					if (call->has("mute")) game_.SetMuted(call->flag("mute", true));
					if (call->flag("restart", false))
						game_.RestartPlanet(call->has("pause") ? call->flag("pause", true) : true);
					else if (call->has("pause")) game_.SetPaused(call->flag("pause", false));
					if (call->has("manual")) game_.SetManual(call->flag("manual", false));
					FlushAudio();
					frame().invalidate();
					call->finish(telemetry_result());
				};
				host.add(std::move(t), ui::agent_tier::write, true);
			}
		}

		int run_console_mode() override
		{
			if (!profileRefused_) return shell::run_console_mode();
			std::fputs("zpilot: -profile names a folder: -profile:<folder>.\n", stderr);
			return 2;
		}

		std::string agent_view(core::json::writer& json, size_t) override
		{
			return ready_ ? game_.Describe(json) : std::string();
		}

		bool init(const std::string_view command_line) override
		{
			hiddenCapture_ = HasParam(command_line, "--capture-headless") ||
			                 HasParam(command_line, "-capture-headless");
			capture_ = hiddenCapture_ || HasParam(command_line, "-capture");
			// A capture never moves the player's window placement, and the headless
			// one paints a real window that never appears or takes the keyboard.
			initial_options().remember_placement = !capture_;
			if (hiddenCapture_) initial_options().offscreen = true;
			if (capture_)
			{
				if (!PrepareCaptureProfile())
				{
					quit(1);
					return false;
				}
			}
			else
			{
				// An agent's session reads the player's record but saves nothing to it, as libdesktop keeps a
				// session's settings, unless -profile gave it a record of its own.
				Profile::UseFolder(profile_);
				Profile::ReadOnly(profile_.is_empty() && agent() != nullptr);
			}
			if (!shell::init(command_line))
			{
				Fail("platform window creation failed");
				quit(1);
				return false;
			}
			return true;
		}

		ui::element_ptr make_content() override
		{
			return std::make_unique<ui::canvas_element>([this](render::draw_context& dc, const core::recti bounds)
			{
				if (!ready_)
				{
					dc.draw_rect(bounds, core::color(0, 0, 0, 1));
					return;
				}
				const double start = core::now();
				game_.Draw(dc, bounds);
				if (shooting_) return;
				const double ms = (core::now() - start) * 1000.0;
				drawMs_ += ms;
				drawPeakMs_ = std::max(drawPeakMs_, ms);
				++draws_;
			});
		}

		bool start(std::string_view) override
		{
			if (hiddenCapture_ && !OffscreenVerified())
			{
				Fail("headless capture window appeared or took focus");
				quit(1);
				return false;
			}
			if (!synth_.Init()) core::log("zpilot", "audio unavailable, continuing silently");
			if (!game_.Init(&input_))
			{
				Fail("game initialisation failed");
				quit(1);
				return false;
			}
			// A window nobody sees is not heard either - the headless capture's, or
			// an agent's session's out of sight, which F3 unmutes.
			if (options().offscreen) game_.SetMuted(true);
			FlushAudio();
			SyncView();
			ready_ = true;
			return true;
		}

		void step(const double seconds) override
		{
			Advance(seconds);
			// A capture's shots of a frame are taken once its step has run.
			if (capture_) Shoot(captureFrame_);
		}

		bool key(const platform::key key, const platform::key_state keys) override
		{
			// Alt combinations belong to the native caption and system-menu path.
			return !keys.alt && Input::KeyFor(key) != KEY_COUNT;
		}

		// The pointer's buttons are keys like any other: fire and tractor. A double click's second press is a press.
		bool on_event(const ui::frame_event& event) override
		{
			return ui::dispatch_or(event, [this](const ui::frame_event& e) { return shell::on_event(e); },
			                       [this](const ui::pointer_down_event& e)
			{
				shell::on_event(e);
				SetPointerKey(e.button, true);
			},
			                       [this](const ui::double_click_event& e)
			{
				shell::on_event(e);
				SetPointerKey(e.button, true);
			}, [this](const ui::pointer_up_event& e)
			{
				shell::on_event(e);
				SetPointerKey(e.button, false);
			});
		}

		// Steps stand still while minimized, so the engine and the beam must not
		// go on droning at their last level.
		void minimized() override
		{
			synth_.SetThrust(0.0f);
			synth_.SetTractor(0.0f, 0.0f);
		}

		int main_loop() override
		{
			if (!capture_)
			{
				const int result = shell::main_loop();
				if (synth_.AudioFailed()) core::log("zpilot", "audio stream failed, continuing silently");
				return result;
			}
			return RunCapture();
		}

		void stop() override
		{
			ready_ = false;
			synth_.Shutdown();
			Profile::UseFolder({});
			Profile::ReadOnly(false);
		}

	private:
		void Fail(std::string message)
		{
			if (startupError_.empty()) startupError_ = std::move(message);
			core::log("zpilot", startupError_);
			if (capture_) platform::write_stdout("FAIL zpilot: " + startupError_ + "\n");
		}

		// The offscreen window is shown so that it paints, but kept from the desktop by the application, and never
		// focused or brought to the front.
		bool OffscreenVerified() const { return !frame().has_focus() && ui::is_hidden_from_desktop(frame()); }

		// The camera frames the shots' shape in a capture and the window's in play.
		void SyncView()
		{
			const core::recti bounds = content_bounds();
			if (capture_ || bounds.is_empty()) game_.SetView(kShotExtent.cx, kShotExtent.cy);
			else game_.SetView(bounds.width(), bounds.height());
		}

		void FlushAudio()
		{
			const AudioState& state = game_.Audio();
			synth_.SetMuted(state.muted);
			synth_.SetThrust(state.thrust);
			synth_.SetTractor(state.tractor, state.tractorTension);
			synth_.SetMusic(state.musicIntensity, state.musicSeed);
			for (const AudioEvent& e : game_.TakeAudioEvents()) synth_.Play(e.id, e.pitch, e.gain, e.delay);
		}

		void Advance(const double seconds)
		{
			SyncView();
			game_.Step(static_cast<float>(seconds));
			FlushAudio();
			if (game_.TakeFullscreenRequest())
			{
				fullscreen_ = !fullscreen_;
				window().full_screen(fullscreen_);
			}
			if (game_.TakeScreenshotRequest())
			{
				const auto stamp = std::chrono::duration_cast<std::chrono::milliseconds>(
									   std::chrono::system_clock::now().time_since_epoch())
				                       .count();
				const core::recti bounds = content_bounds();
				game_.ScreenshotSaved(SaveFrame(std::filesystem::path("zpilot_" + std::to_string(stamp) + ".png"),
				                                {bounds.width(), bounds.height()}));
			}
			if (game_.WantsQuit()) quit(0);
		}

		// The frame as the last step left it, drawn again by the software renderer
		// into a picture of its own.
		bool SaveFrame(const std::filesystem::path& path, const core::sizei extent)
		{
			if (!content() || extent.cx < 1 || extent.cy < 1) return false;
			shooting_ = true;
			const auto picture = ui::render_to_surface(*content(), extent, core::color(0, 0, 0, 1));
			shooting_ = false;
			// Drawing it laid the canvas out at the picture's size; the window's
			// own layout comes back before it paints again.
			frame().layout();
			return picture && SavePng(*picture, path);
		}

		void SetKey(const Key key, const bool down)
		{
			if (down) keys().down(Input::Code(key));
			else keys().up(Input::Code(key));
		}

		// The left button fires and the right holds the tractor; the others are not the game's.
		void SetPointerKey(const platform::pointer_button button, const bool down)
		{
			const platform::key code = button == platform::pointer_button::left    ? kPointerFire
			                           : button == platform::pointer_button::right ? kPointerTractor
			                                                                       : platform::key::none;
			if (code == platform::key::none) return;
			if (down) keys().down(code);
			else keys().up(code);
		}

		// The capture must exercise the same native event path as a player's tap: both edges are queued on the window
		// as the system queues a keyboard's.
		bool QueueTap(const Key key)
		{
			const platform::key code = Input::Code(key);
			return code != platform::key::none && ui::post_key(frame(), code, true) &&
			       ui::post_key(frame(), code, false);
		}

		bool PrepareCaptureProfile()
		{
			// create_folder takes a full path, so the capture's folder is named from where it runs.
			const auto shots = platform::current_directory().combine("shots");
			const auto created = platform::create_folder(shots);
			if (created.failed() && !platform::is_directory(shots))
			{
				Fail("capture directory creation failed: " + created.error_message);
				return false;
			}

			const core::file_path runProfile = shots.combine_file("profile.dat");
			const auto profileState = platform::file_attributes(runProfile);
			if (profileState.presence == platform::file_presence::unknown)
			{
				Fail("capture profile query failed");
				return false;
			}
			if (profileState.exists() && platform::is_directory(runProfile))
			{
				Fail("capture profile path is a directory");
				return false;
			}
			if (profileState.exists())
			{
				if (hiddenCapture_)
				{
					Fail("headless capture requires a fresh working directory");
					return false;
				}
				const auto removed = platform::delete_file(runProfile);
				if (removed.failed())
				{
					Fail("capture profile cleanup failed: " + removed.error_message);
					return false;
				}
			}
			Profile::UseFolder(shots);
			return true;
		}

		// Steps one frame at a time rather than by the clock, so the script lands
		// on the same frames however long the drawing takes.
		int RunCapture()
		{
			game_.SetMuted(true);
			FlushAudio();
			if (hiddenCapture_) platform::write_stdout("capture: hidden window verified\n");
			const int rendered = run_steps(kCaptureFrames, [this](const int frame)
			{
				captureFailed_ = captureFailed_ || !ScriptFrame(frame);
				return !captureFailed_;
			});
			if (captureFailed_) return 1;
			if (synth_.AudioFailed()) core::log("zpilot", "audio stream failed, continuing silently");
			platform::write_stdout(std::format("capture: {} frames rendered, {} screenshots, states {}\n", rendered,
			                                   shots_, wrongShot_ < 0 ? "PASS" : "FAIL"));
			// What a frame costs to draw on the window's renderer, and a shot on the
			// software one, encoding included.
			platform::write_stdout(
				std::format("capture: {} window frames drawn, mean {:.2f} ms, peak {:.2f} ms; shots {:.0f} ms each\n",
			                draws_, draws_ ? drawMs_ / draws_ : 0.0, drawPeakMs_, shots_ ? shotMs_ / shots_ : 0.0));
			if (rendered != kCaptureFrames || shots_ != (int)std::size(kShots)) return 1;
			return wrongShot_ < 0 ? 0 : kWrongShotExit + wrongShot_;
		}

		// Before the frame's step: the window is still out of sight, the frame's taps
		// have arrived and the script's keys are held or let go. False ends the capture.
		bool ScriptFrame(const int frame)
		{
			if (hiddenCapture_ && !OffscreenVerified())
			{
				Fail("headless capture window appeared or took focus");
				return false;
			}
			bool queuedTap = false;
			for (const Tap& tap : kTaps)
			{
				if (tap.frame != frame) continue;
				if (!QueueTap(tap.key))
				{
					Fail("native capture tap could not be queued");
					return false;
				}
				queuedTap = true;
			}
			if (queuedTap && !platform::pump_events()) return false;
			for (const Beat& beat : kScript)
				if (beat.frame == frame) SetKey(beat.key, beat.down);

			if (frame > 235 && frame < 915)
			{
				SetKey(KEY_UP, (frame % 46) < 13);
				SetKey(KEY_DOWN, (frame % 46) > 30 && (frame % 46) < 36);
				SetKey(KEY_FIRE, (frame % 150) < 8);
				const int c = frame % 260;
				SetKey(KEY_LEFT, c > 200 && c < 213);
				SetKey(KEY_RIGHT, c > 90 && c < 103);
			}
			if (frame > 1110 && frame < 1300)
			{
				SetKey(KEY_UP, (frame % 46) < 15);
				SetKey(KEY_DOWN, (frame % 46) > 32 && (frame % 46) < 38);
				SetKey(KEY_FIRE, (frame % 110) < 8);
				const int c = frame % 300;
				SetKey(KEY_LEFT, c > 230 && c < 244);
				SetKey(KEY_RIGHT, c > 100 && c < 114);
			}
			if (frame >= 1300 && frame < 1430)
			{
				SetKey(KEY_UP, false);
				SetKey(KEY_DOWN, false);
				SetKey(KEY_FIRE, false);
				SetKey(KEY_LEFT, false);
				SetKey(KEY_RIGHT, false);
			}
			if (frame >= 1430) SetKey(KEY_UP, true);
			captureFrame_ = frame;
			return true;
		}

		// The frame's shots, each checked against the screen and planet kShots names for it.
		void Shoot(const int frame)
		{
			for (int i = 0; i < (int)std::size(kShots); ++i)
			{
				const Shot& shot = kShots[i];
				if (shot.frame != frame) continue;
				const double start = core::now();
				if (!SaveFrame(std::filesystem::path(shot.name), kShotExtent))
				{
					Fail(std::format("screenshot publication failed at frame {}", frame));
					captureFailed_ = true;
					return;
				}
				shotMs_ += (core::now() - start) * 1000.0;
				const bool wrong = game_.CurrentMode() != shot.mode ||
				                   (shot.planet >= 0 && game_.CurrentPlanet() != shot.planet);
				++shots_;
				platform::write_stdout(std::format("capture: frame {} mode {} planet {} {}\n", frame,
				                                   static_cast<int>(game_.CurrentMode()), game_.CurrentPlanet(),
				                                   wrong ? "FAIL" : "PASS"));
				if (wrongShot_ < 0 && wrong) wrongShot_ = i;
			}
		}

		Synth synth_;
		Input input_;
		Game game_;
		// The folder -profile names, empty for the player's own; a -profile naming none ends the run.
		core::folder_path profile_;
		bool profileRefused_ = false;
		bool capture_ = false;
		bool hiddenCapture_ = false;
		bool ready_ = false;
		bool shooting_ = false; // the canvas is drawing a shot, not the window
		bool fullscreen_ = false;
		std::string startupError_;
		double drawMs_ = 0.0;
		double drawPeakMs_ = 0.0;
		int draws_ = 0;
		// The capture's frame the script made ready for the step, what its shots
		// came to, and whether a check or a shot ended it.
		int captureFrame_ = 0;
		int shots_ = 0;
		int wrongShot_ = -1;
		double shotMs_ = 0.0;
		bool captureFailed_ = false;
	};

} // namespace

int main(int argc, char** argv)
{
	return ui::run<Application>("zpilot", argc, argv);
}
