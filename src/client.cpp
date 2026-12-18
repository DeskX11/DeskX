
#include <thread>
#include <cmath>
#include <macro.hpp>
#include <net.hpp>
#include <client.hpp>
#include <lz4.hpp>
#include <vidless/src/vidless.h>

namespace client {
namespace {

vidless::dec *codec = nullptr;
bool alive, refresh = false;
byte *lz4m = nullptr;
size_t framemax;

void
screen(void) {
	byte *buff = new byte[framemax];
	net::status status;
	uint64_t size;
	DIE(!buff);

	while (alive) {
		status = net::recv(reinterpret_cast<byte *>(&size), 8);
		BREAK_IF(status == net::status::FAIL);

		size = ntohll(size);
		NEXT_DELAY(status == net::status::EMPTY || size < 2);

		status = net::recv(buff, size);
		if (status != net::status::OK) {
			INFO(ERR"Bad scr package");
			alive = false;
			break;
		}

		size = lz4::decompress(lz4m, buff, size, framemax);
		DIE(!size);
		codec->frame(lz4m, size);
		refresh = true;
#ifdef TEST
	::exit(0);
#endif	
	}
#ifdef TEST
	::exit(1);
#endif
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

	const std::string ip = args["ip"];
	if (ip.empty()) {
		INFO(ERR"Incorrect ip address");
		return 4;
	}

	INFO(NOTE"Trying to connect to " + ip); 
	if (!net::start(ip, port, args.mode())) {
		INFO(ERR"Can't connect to the server");
		net::close();
		return 5;
	}

	const int num = args.num("color-distance");
	const int lz4 = args.num("lz4level");
	const int fps = args.num("fps");
	net::hello msg = {
		static_cast<byte>(num == -1 ?  0 : std::min(254, num)),
		static_cast<byte>(fps  <  1 ? 50 : std::min(255, fps)),
		static_cast<byte>(lz4 == -1 ?  3 : std::min( 12, lz4)),
	};
	if (!net::send(msg)) {
		INFO(ERR"Can't send 'hello' message");
		net::close();
		return 6;
	}

	net::screen srv;
	if (!net::recv(srv)) {
		INFO(ERR"Can't receive screen config");
		net::close();
		return 7;
	}
	if (srv.width < SCR_X_MIN || srv.height < SCR_Y_MIN) {
		INFO(ERR"Screen resolution is too small");
		net::close();
		return 8;
	}
	if (!gui::init()) {
		INFO(ERR"Can't init GUI module");
		net::close();
		return 9;
	}

	double x = gui::width(), y = gui::height();
	if (x < srv.width || y < srv.height) {
		INFO(ERR"Window resolution is less than on server screen");
		net::close();
		return 11;
	}

	vidless::dec::arg arg;
	arg.surf = gui::window(srv.width, srv.height);
	if (!arg.surf) {
		INFO(ERR"Can't create new window");
		net::close();
		return 10;
	}

	arg.height = srv.height;
	arg.width  = srv.width;
	arg.mode   = vidless::step::BIT32 | vidless::fmt::RGB;
	codec = new vidless::dec(arg);
	DIE(!codec);

	framemax = srv.width * srv.height * 4;
	lz4m = new byte[framemax];
	DIE(!lz4m);

	alive = true;
	std::thread thr(screen);
	if (!thr.joinable()) {
		INFO(ERR"Can't start screen thread");
		gui::close();
		net::close();
		return 11;
	}

	byte *buff = new byte[display::emsg];
	std::pair<bool, bool> flags = { false, false};
	display::events elist;
	net::status status;
	DIE(!buff);
	
	INFO(NOTE"Ready to use");
	while (alive) {
		if (refresh && !gui::refresh()) {
			INFO(ERR"Can't refresh surface");
			alive = false;
			break;
		}

		refresh = false;
		flags = gui::events(elist);
		BREAK_IF(flags.second);
		NEXT_IF(!flags.first);

		elist.pack(buff);
		status = net::send(buff, display::emsg);
		BREAK_IF(status != net::status::OK);
	}

	INFO(NOTE"Session is dropped, waiting for"
			 " work to complete");
	alive = false;
	thr.join();
	delete[] buff;
	delete[] lz4m;
	gui::close();
	net::close();
	delete codec;
	INFO(NOTE"Quit");
	return 0;
}

}