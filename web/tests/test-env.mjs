import path from 'node:path';
import {existsSync} from 'node:fs';
import {fileURLToPath} from 'node:url';
export const web=fileURLToPath(new URL('../',import.meta.url));
const parent=fileURLToPath(new URL('../../',import.meta.url));
export const project=existsSync(path.join(parent,'source/main.cpp'))?parent:path.join(parent,'WOTW-NX');
export const work=process.env.WOTW_TEST_WORK||path.dirname(project);
export const fixtureRoot=process.env.WOTW_FIXTURE_ROOT||path.dirname(work);
