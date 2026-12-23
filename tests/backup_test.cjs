// Run with Node 22+ against the two scripts embedded in the device.
const assert = require('node:assert/strict');
const fs = require('node:fs');
const path = require('node:path');
const {createDecipheriv, pbkdf2Sync} = require('node:crypto');
const source = name => fs.readFileSync(path.join(__dirname, '../web', name), 'utf8');
const backup = Function(source('noble.js')+'\n'+source('backup.js')+'\nreturn backupFile;')();

(async()=>{
 const pass='Pässwort mit Leerzeichen';
 const data={version:2,wifi:{ssid:'Büro',password:'example-secret'},profile:{name:'Werkstatt'},
    printer:{enabled:true,ip:'192.168.10.42',serial:'00M123456789012',code:'1234abcd'}};
 const plain = await backup.create(data, '');
 const read = file=>backup.parse(JSON.stringify(file));
 assert.deepEqual(await backup.open(read(plain),''), data);
 assert.throws(()=>read(data));
 assert.throws(()=>read({...plain,version:2}));
 assert.throws(()=>backup.parse('{'));
 const sealed=await backup.create(data,pass);
 assert(!JSON.stringify(sealed).includes('example-secret'));
 assert(!JSON.stringify(sealed).includes(data.printer.code));
 assert.deepEqual(await backup.open(read(sealed),pass),data);
 await assert.rejects(backup.open(sealed,'wrong'));
 const raw=Buffer.from(sealed.data,'base64');
 const key=pbkdf2Sync(pass,Buffer.from(sealed.salt,'base64'),600000,32,'sha256');
 const cipher=createDecipheriv('aes-256-gcm',key,Buffer.from(sealed.iv,'base64'));
 cipher.setAAD(Buffer.from('PandaLED-Backup/v1/PBKDF2-SHA256/600000/AES-256-GCM'));
 cipher.setAuthTag(raw.subarray(-16));
 assert.deepEqual(JSON.parse(Buffer.concat([cipher.update(raw.subarray(0,-16)),cipher.final()])),data);
 raw[0]^=1;
 await assert.rejects(backup.open({...sealed,data:raw.toString('base64')},pass));
 console.log('PASS: plain and encrypted backups, interoperability, wrong password and tampering');
})().catch(err=>{console.error(err);process.exitCode=1});
