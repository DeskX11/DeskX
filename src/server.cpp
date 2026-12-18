
#include <thread>
#include <string.h>
#include <stdlib.h>
#include <macro.hpp>
#include <net.hpp>
#include <display.hpp>
#include <server.hpp>
#include <lz4.hpp>
#include <vidless/src/vidless.h>

namespace server {
namespace {

vidless::enc *codec = nullptr;
display::tpl *disp  = nullptr;
size_t framemax;
bool alive;

byte
session_type(void) {
#if OS != LINUX
	return 0;
#else
	std::string env(::getenv("XDG_SESSION_TYPE"));
	for (auto &c : env) {
		c = std::tolower(c);
	}
	return env == "wayland" ? WAYLAND : (env == "x11" ? X11 : TTY);
#endif
}

void
events(void) {
	byte *buff = new byte[display::emsg];
	display::events elist;
	net::status ret;
	DIE(!buff);
	
	while (alive) {
		ret = net::recv(buff, display::emsg);
		BREAK_IF(ret == net::status::FAIL);
		NEXT_DELAY(ret == net::status::EMPTY);
		elist.set(buff);
		disp->set(elist);
	}

	alive = false;
	delete[] buff;
}

}

int
start(const args &args) {
	const int port = args.num("port");
	if (port < 1) {
		INFO(ERR"Incorrect port number");
		return 3;
	}

	if (!net::start(args["bind-ip"], port, args.mode())) {
		INFO(ERR"Can't start TCP server");
		net::close();
		return 4;
	}

	disp = display::get(session_type());
	if (!disp) {
		INFO(ERR"Unsupported screen session type");
		net::close();
		return 5;
	}
	if (!disp->init()) {
		INFO(ERR"Can't init screen session");
		disp->close();
		delete disp;
		net::close();
		return 6;
	}

	for (net::hello usr;;) {
		net::kick();
		NEXT_DELAY(!net::connection() || !net::recv(usr));

		usr.delta = std::min(byte{0xFE}, usr.delta);
		usr.fps   = std::max(byte{0x01}, usr.fps);
		usr.lz4   = std::max(byte{0x01}, usr.lz4);
		usr.lz4   = std::min(byte{0x12}, usr.lz4);
		net::screen res;
		std::tie(res.width, res.height) = disp->res();
		NEXT_IF(!net::send(res));

		alive = true;
		std::thread keys(events);
		DIE(!keys.joinable());

		vidless::enc::arg arg;
		arg.diff   = usr.delta;
		arg.width  = res.width;
		arg.height = res.height;
		arg.mode   = vidless::fmt::RGB | (disp->step() == 3 ? vidless::step::BIT24
															: vidless::step::BIT32);
		codec = new vidless::enc(arg);
		DIE(!codec);

		framemax = res.width * res.height * 4;
		byte *buff = new byte[framemax + 8];
		DIE(!buff);

		std::chrono::milliseconds delay(1000 / usr.fps);
		auto now = NOW_MSEC, prev = now;
		display::pixs pixs;
		net::status status;
		uint64_t size;

		while (alive) {
			now = NOW_MSEC;
			if (now - prev < delay) {
				prev = delay - (now - prev);
				std::this_thread::sleep_for(prev);
			}

			prev = std::move(now);
			disp->refresh(pixs);
			byte *frame = codec->frame(pixs.ptr, size);
			NEXT_IF(!size);

			size = lz4::compress(buff + 8, frame, size, usr.lz4);
			uint64_t num = htonll(size);
			::memcpy(buff, &num, 8);
			size += 8;

			status = net::send(buff, size);
			BREAK_IF(status != net::status::OK);
#ifdef TEST
	::exit(0);
#endif
		}
#ifdef TEST
	::exit(1);
#endif
		alive = false;
		keys.join();
		delete[] buff;
		delete codec;
	}

	net::close();
	disp->close();
	delete disp;
	return 7;
}

}