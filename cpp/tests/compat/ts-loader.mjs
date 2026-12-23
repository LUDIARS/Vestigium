// TS の CLI を npm install なしで動かす。Node 22.18 以上の型の取り除きを使い、import の .js を .ts に読み替える。
import { registerHooks } from 'node:module';

registerHooks({
  resolve(specifier, context, next) {
    const relative = specifier.startsWith('.') && specifier.endsWith('.js') && context.parentURL?.endsWith('.ts');
    return next(relative ? `${specifier.slice(0, -3)}.ts` : specifier, context);
  },
});
