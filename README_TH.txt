PEEP ImGui Optimizer (Windows 10/11, x64)

สิ่งที่ทำได้:
- สร้าง System Restore Point (ต้องเปิด System Protection ไว้ก่อน)
- สำรอง Registry keys ก่อนแก้ไข
- ปิด Windows Game DVR / Background Capture ของบัญชีผู้ใช้ปัจจุบัน
- ปิด Mouse Acceleration ของบัญชีผู้ใช้ปัจจุบัน
- คืนค่า Registry จากไฟล์สำรองที่โปรแกรมสร้างไว้

ข้อจำกัดและความปลอดภัย:
- โปรแกรมไม่ปรับ TCP/QoS ให้เน็ตช้าลง ไม่ทำ packet loss, lag switch หรือจำกัด bandwidth เพื่อเอาเปรียบผู้เล่นอื่น
- ไม่เปลี่ยน TCP auto-tuning, RSS, DNS, firewall, Defender, power plan หรือ service สำคัญ
- ค่า Game DVR และ Mouse Acceleration จะเปลี่ยนเฉพาะบัญชี Windows ปัจจุบัน
- ก่อน Apply ให้ปิดเกมและโปรแกรมที่กำลังใช้งาน
- Restore ใช้ไฟล์ .reg ที่โปรแกรม export ไว้ก่อน Apply; หากไม่มี backup จะไม่ทำการคืนค่าแบบเดาสุ่ม

วิธี Build:
1. ติดตั้ง Visual Studio 2022 (Desktop development with C++) และ CMake.
2. เปิดโฟลเดอร์นี้ใน Developer Command Prompt หรือดับเบิลคลิก build.bat
3. ต้องมีอินเทอร์เน็ตครั้งแรกเพื่อให้ CMake ดาวน์โหลด Dear ImGui จาก GitHub
4. ไฟล์ EXE จะอยู่ที่ build\Release\PEEP_Optimizer.exe

หมายเหตุ:
- การสร้าง EXE จริงต้อง build บน Windows ด้วย Visual Studio toolchain
- ควรเปิดโปรแกรมแบบ Run as administrator เพื่อสร้าง Restore Point
