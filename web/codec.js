import createCodec from './xmf-codec.js';
let instance;
export async function assetCodec(options){
 const m=instance ||= await createCodec(options);
 function allocate(data){const p=m._malloc(data.length||1);if(!p)throw Error('Not enough browser memory for this asset.');m.HEAPU8.set(data,p);return p;}
 return {
  inspect(data){const p=allocate(data);try{if(!m._inspect_asset(p,data.length))throw Error(m.UTF8ToString(m._result_error()));}finally{m._free(p);}},
  preview(data){const p=allocate(data);try{if(!m._preview_image(p,data.length))throw Error(m.UTF8ToString(m._result_error()));
    return {width:m._preview_width(),height:m._preview_height(),rgba:m.HEAPU8.slice(m._result_data(),m._result_data()+m._result_size())};
   }finally{m._free(p);}
  },
  normalize(data,kitchen){const p=allocate(data);let q;
   try{q=allocate(kitchen);if(!m._normalize_arena(p,data.length,q,kitchen.length))throw Error(m.UTF8ToString(m._result_error()));
    return m.HEAPU8.slice(m._result_data(),m._result_data()+m._result_size());
   }finally{m._free(p);if(q)m._free(q);}
  },
  convert(data,kitchen){const p=allocate(data);let q;
   try{q=allocate(kitchen);if(!m._convert_arena(p,data.length,q,kitchen.length))throw Error(m.UTF8ToString(m._result_error()));
    return m.HEAPU8.slice(m._result_data(),m._result_data()+m._result_size());
   }finally{m._free(p);if(q)m._free(q);}
  }
 };
}
