"""Upload the two-sound image through the temporary FRAM_Loader sketch."""
import argparse, pathlib, struct, time
import serial
from serial.tools import list_ports

def main():
    p=argparse.ArgumentParser(); p.add_argument('port',nargs='?'); args=p.parse_args()
    port=args.port
    if not port:
        for x in list_ports.comports(): print(x.device, x.description)
        port=input('Port COM du Pro Micro : ').strip()
    data=pathlib.Path(__file__).with_name('FRAM_Sounds.bin').read_bytes()
    if not 16<len(data)<=32768: raise ValueError('Image invalide')
    with serial.Serial(port,115200,timeout=3,write_timeout=3) as s:
        time.sleep(1); s.reset_input_buffer(); s.write(b'?')
        if s.readline().strip()!=b'FRAM16': raise RuntimeError('Televerser FRAM_Loader.ino et fermer le moniteur serie.')
        def command(op,addr,n,payload=b''):
            s.write(op+struct.pack('<HB',addr,n)+payload)
            if s.read(1)!=b'K': raise IOError(f'Erreur FRAM a {addr:#06x}')
            if op==b'R':
                result=s.read(n)
                if len(result)!=n: raise IOError('Lecture incomplete')
                return result
        def write_verify(addr,chunk):
            command(b'W',addr,len(chunk),chunk)
            if command(b'R',addr,len(chunk))!=chunk: raise IOError(f'Verification echouee a {addr:#06x}')
        # Invalidate first, commit signature only after all payload bytes verified.
        write_verify(0,bytes(16))
        for addr in range(16,len(data),28):
            write_verify(addr,data[addr:addr+28]); print(f'\r{min(addr+28,len(data))}/{len(data)} octets',end='',flush=True)
        write_verify(0,data[:16]); print('\nFRAM programmee et verifiee. Televerser Sound_MYCA_AVR_I2S.')
if __name__=='__main__': main()
