#include "Input.h"

namespace zp
{

	namespace
	{

		struct Binding
		{
			platform::key codes[3] = {};
			int count = 0;
		};

		constexpr Binding BindingFor(const Key key)
		{
			using pk = platform::key;
			switch (key)
			{
			case KEY_LEFT: return {{pk::left, pk::a}, 2};
			case KEY_RIGHT: return {{pk::right, pk::d}, 2};
			case KEY_UP: return {{pk::up, pk::w}, 2};
			case KEY_DOWN: return {{pk::down, pk::s}, 2};
			case KEY_FIRE: return {{pk::space, kPointerFire}, 2};
			case KEY_TRACTOR: return {{pk::shift, pk::e, kPointerTractor}, 3};
			case KEY_SHIELD: return {{pk::control, pk::q}, 2};
			case KEY_SLOW: return {{pk::tab, pk::f}, 2};
			case KEY_START: return {{pk::enter}, 1};
			case KEY_PAUSE: return {{pk::p}, 1};
			case KEY_RESTART: return {{pk::r}, 1};
			case KEY_QUIT: return {{pk::escape}, 1};
			case KEY_HELP: return {{pk::f1}, 1};
			case KEY_MUTE: return {{pk::f3}, 1};
			case KEY_FULLSCREEN: return {{pk::f11}, 1};
			case KEY_SHOT: return {{pk::f12}, 1};
			default: return {};
			}
		}

	} // namespace

	bool Input::Down(const Key k) const
	{
		const Binding b = BindingFor(k);
		for (int i = 0; i < b.count; ++i)
			if (keys_->held(b.codes[i])) return true;
		return false;
	}

	bool Input::Pressed(const Key k) const
	{
		const Binding b = BindingFor(k);
		for (int i = 0; i < b.count; ++i)
			if (keys_->pressed(b.codes[i])) return true;
		return false;
	}

	platform::key Input::Code(const Key k)
	{
		const Binding b = BindingFor(k);
		return b.count > 0 ? b.codes[0] : platform::key::none;
	}

	Key Input::KeyFor(const platform::key code)
	{
		for (int k = 0; k < KEY_COUNT; ++k)
		{
			const Binding b = BindingFor(static_cast<Key>(k));
			for (int i = 0; i < b.count; ++i)
				if (b.codes[i] == code) return static_cast<Key>(k);
		}
		return KEY_COUNT;
	}

} // namespace zp
