// SPDX-License-Identifier: GPL-2.0-or-later
import { mixClip, MixError } from './mix-video.js';

self.onmessage = async ({data:{file, pair}}) => {
  try {
    const result = await mixClip(file,pair,percent=>self.postMessage({percent}));
    self.postMessage(result,[result.buffer]);
  } catch (error) {
    self.postMessage({failure:error instanceof MixError ? error.message :
      'Couldn’t create this MP4. Try the editor or FFmpeg instructions below.'});
  }
};
