// SPDX-License-Identifier: GPL-2.0-or-later
import { extract, TrackError } from './extract.js';

self.onmessage = async ({data:{file, index}}) => {
  try {
    const result = await extract(file,index,percent => self.postMessage({percent}));
    self.postMessage(result,[result.buffer]);
  } catch (error) {
    self.postMessage({failure:error instanceof TrackError ? error.message :
      'Couldn’t copy this track. Try the full WAV instructions below.'});
  }
};
