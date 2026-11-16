package apps;

import com.raptor.natives.RaptorNative;

public class Main {
    public static void main(String[] args) throws Throwable {

        System.out.println("loading Raptor");
        Client client =  new Client();
        System.out.println("Started");
        Thread script = client.start();
        script.join();
        System.out.println("Done");
    }
}
