// Screen viewer: a tiny HTTP server (default 127.0.0.1:8081, env SIM_VIEW_PORT) serving the framebuffer.
//   /            page that refreshes the screen every 200 ms at 2x with crisp pixels
//   /screen.png  /screen.bmp   current frame (240x240)
#pragma once
void viewerBegin();
void viewerPoll();  // call from the main loop; serves at most one request
